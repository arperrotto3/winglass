#include "tray.h"
#include <algorithm>
#include <atomic>
#include <mutex>
#include <thread>

const wchar_t* const OUR_TRAY = L"WinGlass tray";

HWND windowsTray() {
    wchar_t t[32];
    for (HWND w = nullptr; (w = FindWindowExW(nullptr, w, L"Shell_TrayWnd", nullptr));)
        if (!GetWindowTextW(w, t, 32) || lstrcmpW(t, OUR_TRAY)) return w;
    return nullptr;
}

namespace {
// What travels between programs. Handles are 32 bits wide here, whatever the program is.
#pragma pack(push, 4)
struct Note {
    DWORD size, window, id, flags, callback, icon;
    WCHAR tip[128];
    DWORD state, stateMask;
    WCHAR info[256];
    DWORD version;
    WCHAR infoTitle[64];
    DWORD infoFlags;
    GUID guid;
    DWORD balloonIcon;
};
struct TrayData { DWORD signature, message; Note note; };
struct BarData { DWORD size, window, callback, edge; RECT rc; DWORD param, align; };
struct BarMessage { BarData data; DWORD message, pad; ULONGLONG shared; DWORD process, pad2; };
#pragma pack(pop)

std::mutex lock;
std::vector<TrayIcon> icons;
std::atomic<HWND> ours{nullptr};
HWND tell;
UINT message_;
DWORD thread_;
std::atomic<bool> quit{false}, running{false};
unsigned serial;
Com<IWICImagingFactory> wic;

std::wstring programOf(HWND w) {
    DWORD pid = 0, n = 1024;
    wchar_t b[1024];
    GetWindowThreadProcessId(w, &pid);
    HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!p) return L"?";
    BOOL ok = QueryFullProcessImageNameW(p, 0, b, &n);
    CloseHandle(p);
    return ok ? lower(std::wstring(b, n)) : L"?";
}
std::vector<BYTE> pixels(IWICBitmap* b) {
    UINT w = 0, h = 0;
    b->GetSize(&w, &h);
    std::vector<BYTE> v(w * h * 4 + 4);
    v[0] = (BYTE)w;
    if (FAILED(b->CopyPixels(nullptr, w * 4, w * h * 4, v.data() + 4))) v.clear();
    return v;
}
bool same(IWICBitmap* a, IWICBitmap* b) { return a && b && pixels(a) == pixels(b); }
// True if this was an icon we know, or know now.
// Many programs send the same icon again and again; `changed` is only for what can be seen.
bool note(const TrayData& d, bool& changed) {
    const Note& n = d.note;
    HWND w = reinterpret_cast<HWND>((INT_PTR)(int)n.window);
    bool guid = n.flags & NIF_GUID;
    std::lock_guard<std::mutex> g(lock);
    auto it = std::find_if(icons.begin(), icons.end(), [&](const TrayIcon& i) { return guid ? i.hasGuid && IsEqualGUID(i.guid, n.guid) : i.window == w && i.id == n.id; });
    if (d.message == NIM_DELETE) {
        if (it == icons.end()) return false;
        icons.erase(it);
        return changed = true;
    }
    if (d.message == NIM_SETVERSION) {
        if (it != icons.end()) it->version = n.version;
        return it != icons.end();
    }
    if (d.message != NIM_ADD && d.message != NIM_MODIFY) return false;
    if (it == icons.end()) {
        // A program that was here before us may only ever change its icon.
        if (d.message == NIM_MODIFY && !(n.flags & NIF_ICON)) return false;
        if (!IsWindow(w)) return false;
        TrayIcon i;
        i.window = w;
        i.id = n.id;
        i.guid = n.guid;
        i.hasGuid = guid;
        i.key = programOf(w) + L"#" + std::to_wstring(n.id);
        icons.push_back(i);
        it = icons.end() - 1;
        changed = true;
    }
    if (IsWindow(w)) it->window = w;
    if (n.flags & NIF_MESSAGE) it->callback = n.callback;
    if (n.flags & NIF_TIP) {
        std::wstring t(n.tip, wcsnlen(n.tip, 128));
        changed |= t != it->tip;
        it->tip = t;
    }
    if (n.flags & NIF_STATE && n.stateMask & NIS_HIDDEN) {
        bool h = n.state & NIS_HIDDEN;
        changed |= h != it->hidden;
        it->hidden = h;
    }
    if (n.flags & NIF_ICON) {
        // The program may throw its icon away as soon as we answer.
        if (HICON h = CopyIcon(reinterpret_cast<HICON>((INT_PTR)(int)n.icon))) {
            Com<IWICBitmap> raw;
            Com<IWICFormatConverter> c;
            if (wic && SUCCEEDED(wic->CreateBitmapFromHICON(h, raw.put())) && SUCCEEDED(wic->CreateFormatConverter(c.put())) &&
                SUCCEEDED(c->Initialize(raw.p, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)))
{
                Com<IWICBitmap> now;
                wic->CreateBitmapFromSource(c.p, WICBitmapCacheOnLoad, now.put());
                if (now && !same(now.p, it->icon.p)) {
                    it->icon = now;
                    it->serial = ++serial;
                    changed = true;
                }
            }
            DestroyIcon(h);
        }
    }
    return true;
}

// A program that crashed leaves its icon behind.
void prune() {
    std::lock_guard<std::mutex> g(lock);
    size_t n = icons.size();
    icons.erase(std::remove_if(icons.begin(), icons.end(), [](const TrayIcon& i) { return !IsWindow(i.window); }), icons.end());
    if (n != icons.size()) PostMessageW(tell, message_, 0, 0);
}
LRESULT forward(HWND to, UINT m, WPARAM w, LPARAM l) {
    DWORD_PTR r = 0;
    // A sleeping Explorer must not stop every program with an icon.
    return SendMessageTimeoutW(to, m, w, l, SMTO_ABORTIFHUNG, 2000, &r) ? (LRESULT)r : 0;
}
// Questions about the taskbar ("where are you?") come with a piece of memory that was shared with us
// alone. The real taskbar gets a piece of its own, and its answer is copied back.
LRESULT forwardBar(HWND to, WPARAM w, const COPYDATASTRUCT& c) {
    using Alloc = HANDLE(WINAPI*)(const void*, DWORD, DWORD);
    using Lock = void*(WINAPI*)(HANDLE, DWORD);
    using Unlock = BOOL(WINAPI*)(void*);
    using Free = BOOL(WINAPI*)(HANDLE, DWORD);
    static HMODULE lib = LoadLibraryExW(L"shlwapi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    auto f = [](const char* n) { return reinterpret_cast<void*>(GetProcAddress(lib, n)); };
    static auto alloc = reinterpret_cast<Alloc>(f("SHAllocShared"));
    static auto lock_ = reinterpret_cast<Lock>(f("SHLockShared"));
    static auto unlock = reinterpret_cast<Unlock>(f("SHUnlockShared"));
    static auto free_ = reinterpret_cast<Free>(f("SHFreeShared"));
    BarMessage m;
    COPYDATASTRUCT copy = c;
    if (c.cbData != sizeof m) return forward(to, WM_COPYDATA, w, reinterpret_cast<LPARAM>(&c));
    memcpy(&m, c.lpData, sizeof m);
    if (!m.shared || !alloc || !lock_ || !unlock || !free_) return forward(to, WM_COPYDATA, w, reinterpret_cast<LPARAM>(&c));
    DWORD pid = 0;
    GetWindowThreadProcessId(to, &pid);
    HANDLE from = reinterpret_cast<HANDLE>((ULONG_PTR)m.shared), other = nullptr;
    LRESULT r = 0;
    if (void* a = lock_(from, GetCurrentProcessId())) {
        if ((other = alloc(a, sizeof(BarData), pid))) {
            m.shared = reinterpret_cast<ULONG_PTR>(other);
            copy.lpData = &m;
            r = forward(to, WM_COPYDATA, w, reinterpret_cast<LPARAM>(&copy));
            if (void* b = lock_(other, pid)) memcpy(a, b, sizeof(BarData)), unlock(b);
            free_(other, pid);
        }
        unlock(a);
    }
    return r;
}

LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_COPYDATA: {
        auto& c = *reinterpret_cast<COPYDATASTRUCT*>(l);
        HWND to = windowsTray();
        if (c.dwData == 0) return to ? forwardBar(to, w, c) : 0;
        bool known = false, changed = false;
        if (c.dwData == 1 && c.lpData && c.cbData >= 8 + 24) {
            TrayData d{};
            memcpy(&d, c.lpData, std::min<size_t>(sizeof d, c.cbData));
            known = note(d, changed);
            if (changed) PostMessageW(tell, message_, 0, 0);
        }
        // Windows refuses an icon that it has already. To the program it was accepted.
        LRESULT r = to ? forward(to, m, w, l) : 0;
        return r ? r : known;
    }
    case WM_TIMER: {
        // Programs find the highest one, so that has to be ours.
        if (FindWindowW(L"Shell_TrayWnd", nullptr) != h) SetWindowPos(h, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        prune();
        return 0;
    }
    case WM_DESTROY: ours = nullptr; return 0;
    }
    // Private messages for the taskbar belong to the real one.
    if (m >= WM_USER && m < 0xC000) {
        if (HWND to = windowsTray()) return forward(to, m, w, l);
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
}

void listenForTray(bool on, HWND who, UINT message) {
    if (on == (thread_ != 0)) return;
    if (!on) {
        quit = true;
        PostThreadMessageW(thread_, WM_QUIT, 0, 0);
        // Not before it is gone: it must not outlive the taskbar's return.
        for (int i = 0; i < 100 && running; i++) {
            MSG m;
            PeekMessageW(&m, nullptr, 0, 0, PM_NOREMOVE);
            Sleep(10);
        }
        thread_ = 0;
        std::lock_guard<std::mutex> g(lock);
        icons.clear();
        return;
    }
    tell = who;
    message_ = message;
    quit = false;
    HANDLE ready = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    // A thread of its own: other programs wait for its answers, and must not wait for our drawing.
    std::thread([ready] {
        thread_ = GetCurrentThreadId();
        running = true;
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, __uuidof(IWICImagingFactory), wic.pv());
        WNDCLASSEXW c{};
        c.cbSize = sizeof c;
        c.lpfnWndProc = proc;
        c.hInstance = GetModuleHandleW(nullptr);
        c.lpszClassName = L"Shell_TrayWnd";
        RegisterClassExW(&c);
        SetEvent(ready);
        // Explorer looks for a window of this name too while it starts, and takes ours for its own. So
        // ours is only there while Explorer runs undisturbed: it goes the moment Explorer ends, and
        // comes back when the new taskbar has stood for a few seconds.
        HANDLE explorer = nullptr;
        HWND seen = nullptr;
        ULONGLONG since = 0;
        for (bool first = true; !quit;) {
            if (!ours) {
                HWND t = windowsTray();
                if (t != seen) seen = t, since = GetTickCount64();
                if (t && (IsWindowVisible(t) || first) && (first || GetTickCount64() - since > 5000)) {
                    DWORD pid = 0;
                    GetWindowThreadProcessId(t, &pid);
                    explorer = OpenProcess(SYNCHRONIZE, FALSE, pid);
                    if (explorer) ours = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, c.lpszClassName, OUR_TRAY, WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, c.hInstance, nullptr);
                }
                first = false;
                if (ours) {
                    SetWindowPos(ours, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
                    SetTimer(ours, 1, 500, nullptr);
                    // What programs hear after Explorer has started: "please show your icons again".
                    SendNotifyMessageW(HWND_BROADCAST, RegisterWindowMessageW(L"TaskbarCreated"), 0, 0);
                } else {
                    if (explorer) CloseHandle(explorer), explorer = nullptr;
                    prune();
                }
            }
            DWORD n = explorer ? 1 : 0;
            if (MsgWaitForMultipleObjects(n, &explorer, FALSE, ours ? INFINITE : 250, QS_ALLINPUT) == WAIT_OBJECT_0 && n) {
                if (ours) DestroyWindow(ours);
                CloseHandle(explorer);
                explorer = nullptr;
            }
            MSG m;
            while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
                if (m.message == WM_QUIT) quit = true;
                DispatchMessageW(&m);
            }
        }
        if (ours) DestroyWindow(ours);
        if (explorer) CloseHandle(explorer);
        wic.reset();
        CoUninitialize();
        running = false;
    }).detach();
    WaitForSingleObject(ready, 3000);
    CloseHandle(ready);
}
std::vector<TrayIcon> trayIcons() {
    std::lock_guard<std::mutex> g(lock);
    std::vector<TrayIcon> v;
    for (auto& i : icons) if (!i.hidden && i.icon) v.push_back(i);
    return v;
}
void clickTray(const TrayIcon& i, TrayClick what) {
    if (!i.callback) return;
    DWORD pid = 0;
    GetWindowThreadProcessId(i.window, &pid);
    AllowSetForegroundWindow(pid); // so its menu can come to the front
    POINT p;
    GetCursorPos(&p);
    auto send = [&](UINT event) {
        if (i.version >= 4) PostMessageW(i.window, i.callback, MAKEWPARAM(p.x, p.y), MAKELPARAM(event, i.id));
        else PostMessageW(i.window, i.callback, i.id, event);
    };
    if (what == TrayClick::Right) {
        send(WM_RBUTTONDOWN);
        send(WM_RBUTTONUP);
        if (i.version >= 3) send(WM_CONTEXTMENU);
    } else {
        send(what == TrayClick::Double ? WM_LBUTTONDBLCLK : WM_LBUTTONDOWN);
        send(WM_LBUTTONUP);
        if (i.version >= 3 && what == TrayClick::Left) send(NIN_SELECT);
    }
}
