// Two keys that WinGlass can answer: the Windows key on its own opens our Start menu, and Alt+Tab our
// pictures of all windows. Everything else goes straight on. No key is written down or kept.
#include "app.h"
#include <atomic>
#include <thread>

static DWORD thread;
static std::atomic<bool> wantWin{false}, wantTab{false}, game{false};
static std::atomic<bool> switching{false};
static bool held, alone, eaten[256];
static const ULONG_PTR OURS = 0x57474C53;

// A key without meaning in between, and Windows does not take Win or Alt for pressed alone.
static bool nothing() {
    INPUT i[2]{};
    for (auto& n : i) n.type = INPUT_KEYBOARD, n.ki.wVk = 0xE8, n.ki.dwExtraInfo = OURS;
    i[1].ki.dwFlags = KEYEVENTF_KEYUP;
    return SendInput(2, i, sizeof(INPUT)) == 2;
}
// True if the key stays with us.
static bool answer(const KBDLLHOOKSTRUCT& k, bool down) {
    BYTE v = (BYTE)k.vkCode;
    bool win = v == VK_LWIN || v == VK_RWIN, alt = v == VK_MENU || v == VK_LMENU || v == VK_RMENU;
    auto tell = [](int what) { PostMessageW(app.host, WM_SWITCH, what, 0); };
    if (win && down && !held) {
        held = true;
        // Ctrl+Win and the like are shortcuts too.
        alone = GetAsyncKeyState(VK_CONTROL) >= 0 && GetAsyncKeyState(VK_SHIFT) >= 0 && GetAsyncKeyState(VK_MENU) >= 0;
    } else if (win && !down) {
        if (held && alone && wantWin && nothing()) PostMessageW(app.host, WM_WINKEY, 0, 0);
        held = false;
    } else if (down) {
        alone = false;
    }
    if (alt && !down && switching) {
        switching = false;
        nothing();
        tell(Switcher::DONE);
        return false;
    }
    if (!down) {
        // The release goes where the press went.
        bool ours = eaten[v];
        eaten[v] = false;
        return ours;
    }
    if (alt || win) return false;
    if (v == VK_TAB && k.flags & LLKHF_ALTDOWN && (switching || (wantTab && !game && GetAsyncKeyState(VK_CONTROL) >= 0))) {
        switching = true;
        tell(GetAsyncKeyState(VK_SHIFT) < 0 ? Switcher::BACK : Switcher::NEXT);
        return eaten[v] = true;
    }
    if (!switching) return false;
    switch (v) {
    case VK_LEFT: tell(Switcher::BACK); break;
    case VK_RIGHT: tell(Switcher::NEXT); break;
    case VK_UP: tell(Switcher::UP); break;
    case VK_DOWN: tell(Switcher::DOWN); break;
    case VK_ESCAPE:
        switching = false;
        tell(Switcher::CANCEL);
        break;
    default: return false;
    }
    return eaten[v] = true;
}
static LRESULT CALLBACK hook(int code, WPARAM w, LPARAM l) {
    if (code == HC_ACTION) {
        auto& k = *reinterpret_cast<KBDLLHOOKSTRUCT*>(l);
        if (k.dwExtraInfo != OURS && answer(k, w == WM_KEYDOWN || w == WM_SYSKEYDOWN)) return 1;
    }
    return CallNextHookEx(nullptr, code, w, l);
}
void inGame(bool on) { game = on; }
void stopSwitching() { switching = false; }
void listenForKeys(bool win, bool tab) {
    wantWin = win;
    wantTab = tab;
    bool on = win || tab;
    if (on == (thread != 0)) return;
    if (!on) {
        PostThreadMessageW(thread, WM_QUIT, 0, 0);
        thread = 0;
        return;
    }
    // A thread of its own, so typing never waits for a drawing.
    HANDLE ready = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    std::thread([ready] {
        thread = GetCurrentThreadId();
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
        HHOOK h = SetWindowsHookExW(WH_KEYBOARD_LL, hook, app.inst, 0);
        MSG m;
        PeekMessageW(&m, nullptr, 0, 0, PM_NOREMOVE);
        SetEvent(ready);
        while (GetMessageW(&m, nullptr, 0, 0) > 0) {}
        if (h) UnhookWindowsHookEx(h);
    }).detach();
    WaitForSingleObject(ready, 2000);
    CloseHandle(ready);
}
