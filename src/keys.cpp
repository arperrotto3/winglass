// The Windows key on its own opens our Start menu, if that is wanted. Every other key only answers
// one question: was the Windows key used for something else? Nothing about it is kept.
#include "app.h"
#include <thread>

static DWORD thread;
static bool held, alone;
static const ULONG_PTR OURS = 0x57474C53;

static LRESULT CALLBACK hook(int code, WPARAM w, LPARAM l) {
    if (code == HC_ACTION) {
        auto* k = reinterpret_cast<KBDLLHOOKSTRUCT*>(l);
        if (k->dwExtraInfo != OURS) {
            bool down = w == WM_KEYDOWN || w == WM_SYSKEYDOWN, win = k->vkCode == VK_LWIN || k->vkCode == VK_RWIN;
            if (win && down && !held) {
                held = true;
                // Ctrl+Win and the like are shortcuts too.
                alone = GetAsyncKeyState(VK_CONTROL) >= 0 && GetAsyncKeyState(VK_SHIFT) >= 0 && GetAsyncKeyState(VK_MENU) >= 0;
            } else if (win && !down) {
                if (held && alone) {
                    // A key without meaning in between, and Windows does not open its own menu.
                    INPUT i[2]{};
                    for (auto& n : i) n.type = INPUT_KEYBOARD, n.ki.wVk = 0xE8, n.ki.dwExtraInfo = OURS;
                    i[1].ki.dwFlags = KEYEVENTF_KEYUP;
                    if (SendInput(2, i, sizeof(INPUT)) == 2) PostMessageW(app.host, WM_WINKEY, 0, 0);
                }
                held = false;
            } else if (down && !win) {
                alone = false;
            }
        }
    }
    return CallNextHookEx(nullptr, code, w, l);
}
void listenForWin(bool on) {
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
