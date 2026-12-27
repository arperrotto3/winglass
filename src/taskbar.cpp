#include "taskbar.h"
#include "tray.h"

static void each(void (*f)(HWND)) {
    if (HWND t = windowsTray()) f(t);
    for (HWND t = nullptr; (t = FindWindowExW(nullptr, t, L"Shell_SecondaryTrayWnd", nullptr));) f(t);
}
static APPBARDATA bar() {
    APPBARDATA d{};
    d.cbSize = sizeof d;
    d.hWnd = windowsTray();
    return d;
}
// Explorer writes down that the taskbar hides itself, but not when that is over, and reads it again the
// next time it starts. So what it has written down always stays what the user had chosen, also while the
// taskbar is hidden: neither a crash nor a power cut can then leave it changed.
static void keepWritten(bool hides) {
    static const wchar_t KEY[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StuckRects3";
    BYTE b[256];
    DWORD n = sizeof b;
    if (RegGetValueW(HKEY_CURRENT_USER, KEY, L"Settings", RRF_RT_REG_BINARY, nullptr, b, &n) || n < 9 || b[0] != n) return;
    BYTE want = (BYTE)(hides ? b[8] | 1 : b[8] & ~1); // only this one bit
    if (want == b[8]) return;
    // Without the lowest bit the second one is always set.
    b[8] = want | 2;
    RegSetKeyValueW(HKEY_CURRENT_USER, KEY, L"Settings", REG_BINARY, b, n);
}
void hideTaskbar() {
    if (!windowsTray()) return; // Explorer is just starting
    APPBARDATA d = bar();
    int state = (int)SHAppBarMessage(ABM_GETSTATE, &d), was = readInt(L"taskbarWas", -1);
    // Written down before anything is touched, so a crash cannot lose it.
    if (was < 0) writeInt(L"taskbarWas", was = state);
    if (!(state & ABS_AUTOHIDE)) {
        d = bar();
        d.lParam = ABS_AUTOHIDE;
        SHAppBarMessage(ABM_SETSTATE, &d);
    }
    each([](HWND t) { if (IsWindowVisible(t)) ShowWindow(t, SW_HIDE); });
    keepWritten(was & ABS_AUTOHIDE);
}
void restoreTaskbar() {
    int was = readInt(L"taskbarWas", -1);
    if (was < 0) return;
    // Both may have crashed together. Without a taskbar there is nothing to restore yet.
    for (int i = 0; i < 40 && !windowsTray(); i++) Sleep(250);
    each([](HWND t) { ShowWindow(t, SW_SHOWNA); });
    APPBARDATA d = bar();
    d.lParam = was;
    SHAppBarMessage(ABM_SETSTATE, &d);
    keepWritten(was & ABS_AUTOHIDE);
    writeInt(L"taskbarWas", -1);
}
void startWatcher() {
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    std::wstring line = L"\"" + std::wstring(exe) + L"\" --watch " + std::to_wstring(GetCurrentProcessId());
    STARTUPINFOW s{};
    s.cb = sizeof s;
    PROCESS_INFORMATION p{};
    if (CreateProcessW(exe, &line[0], nullptr, nullptr, FALSE, DETACHED_PROCESS, nullptr, nullptr, &s, &p)) {
        CloseHandle(p.hThread);
        CloseHandle(p.hProcess);
    }
}
void watch(DWORD pid) {
    if (HANDLE p = OpenProcess(SYNCHRONIZE, FALSE, pid)) {
        WaitForSingleObject(p, INFINITE);
        CloseHandle(p);
    }
    restoreTaskbar();
}
