#include "update.h"
#include "json.h"
#include <bcrypt.h>
#include <cstdio>
#include <mutex>
#include <thread>
#include <winhttp.h>

static const wchar_t HOME[] = L"https://github.com/arperrotto3/winglass/releases/download/";
static const wchar_t LATEST[] = L"https://api.github.com/repos/arperrotto3/winglass/releases/latest";
static const wchar_t READY[] = L"Local\\WinGlassReady";

static std::mutex lock;
static Update now;
static std::wstring url, sum;
static size_t size;

Update updateState() {
    std::lock_guard<std::mutex> g(lock);
    return now;
}
static void set(int state, const std::wstring& why = L"") {
    std::lock_guard<std::mutex> g(lock);
    now.state = static_cast<decltype(now.state)>(state);
    now.why = why;
}
static std::wstring self() {
    wchar_t p[MAX_PATH];
    GetModuleFileNameW(nullptr, p, MAX_PATH);
    return p;
}
static std::wstring beside(const wchar_t* kind) {
    std::wstring p = self();
    size_t dot = p.find_last_of(L'.');
    return p.substr(0, dot) + kind;
}
static std::wstring testFile() {
    wchar_t t[MAX_PATH] = L"";
    if (!GetEnvironmentVariableW(L"WINGLASS_TEST", nullptr, 0)) return L"";
    GetEnvironmentVariableW(L"WINGLASS_TEST_UPDATE", t, MAX_PATH);
    return t;
}

static bool get(const std::wstring& address, size_t most, std::string& out) {
    struct H { HINTERNET h; ~H() { if (h) WinHttpCloseHandle(h); } };
    wchar_t host[256], path[2048];
    URL_COMPONENTSW u{};
    u.dwStructSize = sizeof u;
    u.lpszHostName = host, u.dwHostNameLength = 256;
    u.lpszUrlPath = path, u.dwUrlPathLength = 2048;
    if (!WinHttpCrackUrl(address.c_str(), 0, 0, &u) || u.nScheme != INTERNET_SCHEME_HTTPS) return false;
    H s{WinHttpOpen(L"WinGlass", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0)};
    if (!s.h) return false;
    WinHttpSetTimeouts(s.h, 8000, 8000, 8000, 20000);
    H c{WinHttpConnect(s.h, host, u.nPort, 0)};
    H r{c.h ? WinHttpOpenRequest(c.h, L"GET", path, nullptr, nullptr, nullptr, WINHTTP_FLAG_SECURE) : nullptr};
    DWORD code = 0, n = sizeof code;
    if (!r.h || !WinHttpSendRequest(r.h, nullptr, 0, nullptr, 0, 0, 0) || !WinHttpReceiveResponse(r.h, nullptr) ||
        !WinHttpQueryHeaders(r.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &code, &n, nullptr) || code != 200) return false;
    char b[16384];
    for (;;) {
        if (!WinHttpReadData(r.h, b, sizeof b, &n)) return false;
        if (!n) return true;
        if (out.size() + n > most) return false;
        out.append(b, n);
    }
}
static std::wstring sha256(const std::string& data) {
    BCRYPT_ALG_HANDLE a = nullptr;
    BYTE h[32];
    std::wstring s;
    if (BCryptOpenAlgorithmProvider(&a, BCRYPT_SHA256_ALGORITHM, nullptr, 0)) return s;
    BCRYPT_HASH_HANDLE x = nullptr;
    if (!BCryptCreateHash(a, &x, nullptr, 0, nullptr, 0, 0)) {
        if (!BCryptHashData(x, (PUCHAR)data.data(), (ULONG)data.size(), 0) && !BCryptFinishHash(x, h, 32, 0))
            for (BYTE v : h) s += L"0123456789abcdef"[v >> 4], s += L"0123456789abcdef"[v & 15];
        BCryptDestroyHash(x);
    }
    BCryptCloseAlgorithmProvider(a, 0);
    return s;
}
static long long number(const std::wstring& v) {
    int a = 0, b = 0, c = 0;
    if (swscanf(v.c_str() + (v[0] == L'v'), L"%d.%d.%d", &a, &b, &c) < 2) return -1;
    return a * 1000000LL + b * 1000 + c;
}
static bool slurp(const std::wstring& file, std::string& out) {
    FILE* f = _wfopen(file.c_str(), L"rb");
    if (!f) return false;
    char b[16384];
    for (size_t n; (n = fread(b, 1, sizeof b, f)) > 0;) out.append(b, n);
    fclose(f);
    return true;
}

void lookForUpdate(HWND tell, UINT message) {
    {
        std::lock_guard<std::mutex> g(lock);
        if (now.state == Update::Looking || now.state == Update::Fetching || now.state == Update::Fetched) return;
        now.state = Update::Looking;
    }
    PostMessageW(tell, message, 0, 0);
    std::thread([=] {
        std::string text;
        Json j;
        if (!testFile().empty()) {
            std::string data;
            slurp(testFile(), data);
            std::lock_guard<std::mutex> g(lock);
            now.version = L"9.9.9";
            size = data.size();
            sum = sha256(data);
            now.state = Update::Ready;
        } else if (!get(LATEST, 4 << 20, text) || !Json::parse(text, j)) {
            set(Update::Failed, L"Could not reach GitHub");
        } else {
            auto wide = [](const Json* v) { return v ? std::wstring(v->text.begin(), v->text.end()) : L""; };
            std::wstring tag = wide(j.get("tag_name"));
            std::wstring link, hash;
            size_t n = 0;
            if (const Json* all = j.get("assets"))
                for (auto& a : all->list)
                    if (wide(a.get("name")) == L"winglass.exe") {
                        link = wide(a.get("browser_download_url")), hash = wide(a.get("digest"));
                        if (a.get("size")) n = (size_t)a.get("size")->number;
                    }
            // Only a file from this project, and only one whose fingerprint is known.
            bool good = link.rfind(HOME, 0) == 0 && hash.rfind(L"sha256:", 0) == 0 && hash.size() == 71 && n && n < (64u << 20);
            std::lock_guard<std::mutex> g(lock);
            now.state = good && number(tag) > number(L"" WINGLASS_VERSION) ? Update::Ready : Update::Newest;
            now.version = tag.empty() ? L"" : tag.substr(tag[0] == L'v');
            url = link, sum = hash.size() == 71 ? hash.substr(7) : L"", size = n;
        }
        PostMessageW(tell, message, 0, 0);
    }).detach();
}
void fetchUpdate(HWND tell, UINT message) {
    std::wstring from, hash;
    size_t n;
    {
        std::lock_guard<std::mutex> g(lock);
        if (now.state != Update::Ready) return;
        now.state = Update::Fetching;
        from = url, hash = sum, n = size;
    }
    PostMessageW(tell, message, 0, 0);
    std::thread([=] {
        std::string data;
        std::wstring to = beside(L".new.exe"), why;
        bool ok = testFile().empty() ? get(from, 64 << 20, data) : slurp(testFile(), data);
        if (!ok) why = L"The download did not work";
        else if (data.size() != n || sha256(data) != hash) why = L"The download is damaged";
        else {
            FILE* f = _wfopen(to.c_str(), L"wb");
            ok = f && fwrite(data.data(), 1, data.size(), f) == data.size();
            if (f) ok = !fclose(f) && ok;
            if (!ok) why = L"Cannot write next to winglass.exe";
        }
        if (why.empty()) {
            // Does it start here at all? It answers with a number of its own.
            STARTUPINFOW s{};
            s.cb = sizeof s;
            PROCESS_INFORMATION p{};
            std::wstring line = L"\"" + to + L"\" --check";
            DWORD code = 0;
            if (CreateProcessW(to.c_str(), &line[0], nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &s, &p)) {
                // Whoever looks for viruses may want to see it first.
                if (WaitForSingleObject(p.hProcess, 20000) == WAIT_TIMEOUT) TerminateProcess(p.hProcess, 1);
                GetExitCodeProcess(p.hProcess, &code);
                CloseHandle(p.hThread);
                CloseHandle(p.hProcess);
            }
            if (code != 5757) why = L"The new version does not start here";
        }
        if (!why.empty()) DeleteFileW(to.c_str());
        set(why.empty() ? Update::Fetched : Update::Failed, why);
        PostMessageW(tell, message, 0, 0);
    }).detach();
}
static HANDLE run(const std::wstring& exe) {
    STARTUPINFOW s{};
    s.cb = sizeof s;
    PROCESS_INFORMATION p{};
    std::wstring line = L"\"" + exe + L"\"";
    if (!CreateProcessW(exe.c_str(), &line[0], nullptr, nullptr, FALSE, 0, nullptr, nullptr, &s, &p)) return nullptr;
    CloseHandle(p.hThread);
    return p.hProcess;
}
void handOver() {
    std::wstring me = self(), next = beside(L".new.exe"), old = beside(L".old.exe");
    HANDLE ready = CreateEventW(nullptr, TRUE, FALSE, READY);
    DeleteFileW(old.c_str());
    // Windows lets the file of a running program be renamed, but not overwritten.
    if (!MoveFileW(me.c_str(), old.c_str())) {
        run(me);
        return;
    }
    HANDLE p = MoveFileW(next.c_str(), me.c_str()) ? run(me) : nullptr;
    HANDLE both[] = {ready, p};
    if (p && WaitForMultipleObjects(2, both, FALSE, 30000) == WAIT_OBJECT_0) return;
    // It never got anywhere, so everything goes back to how it was.
    if (p) TerminateProcess(p, 1), WaitForSingleObject(p, 3000);
    DeleteFileW(next.c_str());
    MoveFileW(me.c_str(), next.c_str());
    MoveFileW(old.c_str(), me.c_str());
    DeleteFileW(next.c_str());
    run(me);
}
void cleanUpdate() {
    DeleteFileW(beside(L".old.exe").c_str());
    if (updateState().state != Update::Fetching && updateState().state != Update::Fetched) DeleteFileW(beside(L".new.exe").c_str());
}
void sayReady() {
    if (HANDLE e = OpenEventW(EVENT_MODIFY_STATE, FALSE, READY)) SetEvent(e), CloseHandle(e);
}
