#include "taskbar.h"

static void each(void (*f)(HWND)) {
    if (HWND t = FindWindowW(L"Shell_TrayWnd", nullptr)) f(t);
    for (HWND t = nullptr; (t = FindWindowExW(nullptr, t, L"Shell_SecondaryTrayWnd", nullptr));) f(t);
}
static APPBARDATA bar() {
    APPBARDATA d{};
    d.cbSize = sizeof d;
    d.hWnd = FindWindowW(L"Shell_TrayWnd", nullptr);
    return d;
}
void hideTaskbar() {
    if (readInt(L"taskbarWas", -1) < 0) {
        APPBARDATA d = bar();
        // Written down before anything is touched, so a crash cannot lose it.
        writeInt(L"taskbarWas", (int)SHAppBarMessage(ABM_GETSTATE, &d));
    }
    APPBARDATA d = bar();
    d.lParam = ABS_AUTOHIDE;
    SHAppBarMessage(ABM_SETSTATE, &d);
    each([](HWND t) { if (IsWindowVisible(t)) ShowWindow(t, SW_HIDE); });
}
void restoreTaskbar() {
    int was = readInt(L"taskbarWas", -1);
    if (was < 0) return;
    each([](HWND t) { ShowWindow(t, SW_SHOWNA); });
    APPBARDATA d = bar();
    d.lParam = was;
    SHAppBarMessage(ABM_SETSTATE, &d);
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
