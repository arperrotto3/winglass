#include "sense.h"
#include <cstdio>
#include <cstring>
#include <atomic>
#include <mutex>
#include <thread>
#include <algorithm>
#include <pdh.h>
#include <pdhmsg.h>
#include "json.h"

static std::mutex lock;
static Readings last;
static std::atomic<bool> pc{true};
void sensePc(bool on) { pc = on; }
Readings lastReading() {
    std::lock_guard<std::mutex> g(lock);
    return last;
}

static float cpu() {
    static ULONGLONG wasIdle, wasAll;
    FILETIME i, k, u;
    if (!GetSystemTimes(&i, &k, &u)) return 0;
    auto n = [](FILETIME f) { return (ULONGLONG)f.dwHighDateTime << 32 | f.dwLowDateTime; };
    ULONGLONG idle = n(i), all = n(k) + n(u); // the time of the kernel includes the idle one
    float v = all > wasAll ? 100.f * (1 - (float)(idle - wasIdle) / (all - wasAll)) : 0;
    wasIdle = idle;
    wasAll = all;
    return std::clamp(v, 0.f, 100.f);
}

// NVIDIA's own library comes with its driver, and is the only simple way to a temperature.
struct Nvidia {
    using Init = int (*)();
    using Handle = int (*)(unsigned, void**);
    using Temp = int (*)(void*, int, unsigned*);
    struct Use { unsigned gpu, memory; };
    using Rates = int (*)(void*, Use*);
    Temp temp = nullptr;
    Rates rates = nullptr;
    void* card = nullptr;
    Nvidia() {
        HMODULE m = LoadLibraryExW(L"nvml.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!m) return;
        auto f = [&](const char* n) { return reinterpret_cast<void*>(GetProcAddress(m, n)); };
        auto init = reinterpret_cast<Init>(f("nvmlInit_v2"));
        auto handle = reinterpret_cast<Handle>(f("nvmlDeviceGetHandleByIndex_v2"));
        temp = reinterpret_cast<Temp>(f("nvmlDeviceGetTemperature"));
        rates = reinterpret_cast<Rates>(f("nvmlDeviceGetUtilizationRates"));
        if (!init || !handle || init() || handle(0, &card)) card = nullptr;
    }
};
// Any other card: what Task Manager shows, without a temperature.
struct Counter {
    PDH_HQUERY q = nullptr;
    PDH_HCOUNTER c = nullptr;
    Counter() {
        if (PdhOpenQueryW(nullptr, 0, &q) || PdhAddEnglishCounterW(q, L"\\GPU Engine(*engtype_3D)\\Utilization Percentage", 0, &c)) c = nullptr;
        if (c) PdhCollectQueryData(q);
    }
    float read() {
        if (!c || PdhCollectQueryData(q)) return -1;
        DWORD size = 0, n = 0;
        if (PdhGetFormattedCounterArrayW(c, PDH_FMT_DOUBLE, &size, &n, nullptr) != (PDH_STATUS)PDH_MORE_DATA) return -1;
        std::vector<BYTE> b(size);
        auto* item = reinterpret_cast<PDH_FMT_COUNTERVALUE_ITEM_W*>(b.data());
        if (PdhGetFormattedCounterArrayW(c, PDH_FMT_DOUBLE, &size, &n, item)) return -1;
        double sum = 0;
        for (DWORD i = 0; i < n; i++) if (item[i].FmtValue.CStatus == PDH_CSTATUS_VALID_DATA) sum += item[i].FmtValue.doubleValue;
        return (float)std::min(100., sum);
    }
};

// The Claude app keeps a history of its limits in a file. Nothing is asked from the internet, and no login is touched.
static void claude(Readings& r) {
    wchar_t dir[MAX_PATH];
    std::vector<std::wstring> files;
    if (GetEnvironmentVariableW(L"APPDATA", dir, MAX_PATH)) files.push_back(std::wstring(dir) + L"\\Claude\\plan-usage-history.json");
    if (GetEnvironmentVariableW(L"LOCALAPPDATA", dir, MAX_PATH)) {
        std::wstring root = std::wstring(dir) + L"\\Claude-Data\\";
        WIN32_FIND_DATAW d;
        HANDLE h = FindFirstFileW((root + L"*").c_str(), &d);
        if (h != INVALID_HANDLE_VALUE) {
            do if (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY && d.cFileName[0] != L'.') files.push_back(root + d.cFileName + L"\\plan-usage-history.json");
            while (FindNextFileW(h, &d));
            FindClose(h);
        }
    }
    long long now = _time64(nullptr);
    for (auto& name : files) {
        FILE* f = _wfopen(name.c_str(), L"rb");
        if (!f) continue;
        std::string s;
        char b[8192];
        for (size_t n; s.size() < 8u << 20 && (n = fread(b, 1, sizeof b, f)) > 0;) s.append(b, n);
        fclose(f);
        Json j;
        const Json* all;
        if (!Json::parse(s, j) || !(all = j.get("samples"))) continue;
        for (auto& v : all->list) {
            const Json *t = v.get("t"), *u = v.get("u");
            if (!t || !u || t->number / 1000 <= r.seen) continue;
            const Json *five = u->get("fh"), *week = u->get("sd");
            r.seen = (long long)(t->number / 1000);
            // Once the whole window has gone by since, nothing of it is used any more.
            auto left = [&](const Json* x, long long length) { return !x || x->kind != Json::Number ? -1.f : now - r.seen >= length ? 0.f : (float)std::clamp(x->number, 0., 100.); };
            r.five = left(five, 5 * 3600);
            r.week = left(week, 7 * 86400);
        }
    }
}
static Readings read() {
    static int turn;
    static Readings kept;
    Readings r;
    if (turn++ % 15 == 0) kept = {}, claude(kept);
    r.five = kept.five;
    r.week = kept.week;
    r.seen = kept.seen;
    if (!pc) return r;
    static Nvidia nv;
    r.cpu = cpu();
    MEMORYSTATUSEX m{};
    m.dwLength = sizeof m;
    if (GlobalMemoryStatusEx(&m)) r.ram = (float)m.dwMemoryLoad;
    unsigned t;
    Nvidia::Use use;
    if (nv.card && nv.temp && !nv.temp(nv.card, 0, &t)) r.gpuTemp = (float)t;
    if (nv.card && nv.rates && !nv.rates(nv.card, &use)) r.gpu = (float)use.gpu;
    else {
        // Slow to ask, so only every third time.
        static Counter other;
        static float was = -1;
        r.gpu = turn % 3 ? was : was = other.read();
    }
    return r;
}
void startSensing(HWND tell, UINT message) {
    std::thread([=] {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
        for (cpu();; Sleep(1500)) {
            Sleep(500);
            Readings r = read();
            {
                std::lock_guard<std::mutex> g(lock);
                last = r;
            }
            PostMessageW(tell, message, 0, 0);
        }
    }).detach();
}
int probe(const wchar_t* file) {
    read();
    Sleep(1000);
    Readings r = read();
    FILE* f = _wfopen(file, L"w");
    if (!f) return 1;
    fprintf(f, "cpu=%.0f ram=%.0f gpu=%.0f temp=%.0f five=%.0f week=%.0f\n", r.cpu, r.ram, r.gpu, r.gpuTemp, r.five, r.week);
    fclose(f);
    return 0;
}
