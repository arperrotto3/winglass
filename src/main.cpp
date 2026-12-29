// WinGlass: press Alt+Space, type a few letters, press Enter.
#include "app.h"
#include "files.h"
#include <algorithm>
#include <dwmapi.h>
#include <shlobj.h>

Shared app;
const Shortcut SHORTCUTS[3] = {{L"Alt+Space", MOD_ALT, VK_SPACE}, {L"Ctrl+Space", MOD_CONTROL, VK_SPACE}, {L"Ctrl+Shift+Space", MOD_CONTROL | MOD_SHIFT, VK_SPACE}};
static UINT taskbarCreated, showMessage;
static const UINT RETRY = 1;

// ---- settings

std::wstring dataFile(const wchar_t* name) {
    static std::wstring dir = [] {
        wchar_t* p = nullptr;
        std::wstring d;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &p))) d = std::wstring(p) + L"\\WinGlass";
        CoTaskMemFree(p);
        CreateDirectoryW(d.c_str(), nullptr);
        // Starting with this mark, Windows keeps names in every alphabet.
        HANDLE h = CreateFileW((d + L"\\winglass.ini").c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, 0, nullptr);
        if (h != INVALID_HANDLE_VALUE) {
            DWORD n;
            WriteFile(h, "\xFF\xFE", 2, &n, nullptr);
            CloseHandle(h);
        }
        return d + L"\\";
    }();
    return dir + name;
}
int readInt(const wchar_t* key, int fallback) {
    wchar_t b[32];
    GetPrivateProfileStringW(L"winglass", key, L"", b, 32, dataFile(L"winglass.ini").c_str());
    return *b ? _wtoi(b) : fallback;
}
void writeInt(const wchar_t* key, int v) { WritePrivateProfileStringW(L"winglass", key, std::to_wstring(v).c_str(), dataFile(L"winglass.ini").c_str()); }

void Settings::load() {
    auto part = [](const wchar_t* k, float v, float lo, float hi) { return std::clamp(readInt(k, (int)std::lround(v * 100)) / 100.f, lo, hi); };
    shortcut = std::clamp(readInt(L"shortcut", shortcut), 0, 2);
    glass = std::clamp(readInt(L"glass", glass), 0, 2);
    size = part(L"size", size, .8f, 1.4f);
    tint = part(L"tint", tint, 0, 1);
    wallpaper = readInt(L"wallpaper", wallpaper) != 0;
    files = readInt(L"files", files) != 0;
    switchTo = readInt(L"switchTo", switchTo) != 0;
}
void Settings::save() const {
    writeInt(L"shortcut", shortcut);
    writeInt(L"glass", glass);
    writeInt(L"size", (int)std::lround(size * 100));
    writeInt(L"tint", (int)std::lround(tint * 100));
    writeInt(L"wallpaper", wallpaper);
    writeInt(L"files", files);
    writeInt(L"switchTo", switchTo);
}

static const wchar_t RUN[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
bool autostart() { return RegGetValueW(HKEY_CURRENT_USER, RUN, L"WinGlass", RRF_RT_REG_SZ, nullptr, nullptr, nullptr) == ERROR_SUCCESS; }
void setAutostart(bool on) {
    if (!on) {
        RegDeleteKeyValueW(HKEY_CURRENT_USER, RUN, L"WinGlass");
        return;
    }
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    std::wstring v = L"\"" + std::wstring(exe) + L"\" --quiet";
    RegSetKeyValueW(HKEY_CURRENT_USER, RUN, L"WinGlass", REG_SZ, v.c_str(), (DWORD)(v.size() + 1) * 2);
}

// ---- our icon next to the clock

static void trayIcon(DWORD what, const wchar_t* message = nullptr) {
    NOTIFYICONDATAW d{};
    d.cbSize = sizeof d;
    d.hWnd = app.host;
    d.uID = 1;
    d.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    d.uCallbackMessage = WM_TRAY;
    d.hIcon = static_cast<HICON>(LoadImageW(app.inst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_SHARED));
    lstrcpynW(d.szTip, (L"WinGlass \x00B7 " + std::wstring(SHORTCUTS[app.set.shortcut].name)).c_str(), 128);
    if (message) {
        d.uFlags |= NIF_INFO;
        d.dwInfoFlags = NIIF_INFO;
        lstrcpynW(d.szInfoTitle, L"WinGlass", 64);
        lstrcpynW(d.szInfo, message, 256);
    }
    Shell_NotifyIconW(what, &d);
}
static void trayMenu() {
    HMENU m = CreatePopupMenu();
    AppendMenuW(m, MF_STRING, 1, L"Open");
    AppendMenuW(m, MF_STRING, 2, L"Settings");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, 3, L"Quit WinGlass");
    SetMenuDefaultItem(m, 1, FALSE);
    POINT p;
    GetCursorPos(&p);
    SetForegroundWindow(app.host); // or the menu would not close when something else is clicked
    int r = TrackPopupMenu(m, TPM_RETURNCMD, p.x, p.y, 0, app.host, nullptr);
    DestroyMenu(m);
    if (r == 1 && !app.launcher.want) app.launcher.toggle();
    if (r == 2 && !app.settings.want) app.settings.toggle();
    if (r == 3) DestroyWindow(app.host);
}

// ---- everything together

void Shared::style() {
    // The colour of the wallpaper only shines through; the glass stays dark enough to read on.
    Rgb plain{.11f, .11f, .125f}, t = set.wallpaper ? palette.tint : plain;
    paint.accent = set.wallpaper ? palette.accent : Rgb{1, 1, 1};
    for (Panel* p : {(Panel*)&launcher, (Panel*)&settings}) glass(p->hwnd, set.glass, t, std::min(1.f, set.tint + .25f)), p->dirty = true;
}
void Shared::listen() {
    auto& s = SHORTCUTS[set.shortcut];
    UnregisterHotKey(host, 1);
    taken = !RegisterHotKey(host, 1, s.mods | MOD_NOREPEAT, s.key);
    // The other program may be closed later.
    if (taken) SetTimer(host, RETRY, 5000, nullptr);
    else KillTimer(host, RETRY);
    settings.dirty = true;
}
HRESULT Shared::graphics() {
    lost = false;
    for (Panel* p : {(Panel*)&launcher, (Panel*)&settings}) p->want = false, p->a.jump(0), p->surface.drop(), p->dirty = true;
    for (auto* l : {&launcher.all, &launcher.shown, &launcher.fileItems}) for (auto& i : *l) i->bitmap.reset();
    return gfx.init();
}

static LRESULT CALLBACK hostProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m && m == taskbarCreated) return trayIcon(NIM_ADD), 0; // Explorer has started anew
    if (m && m == showMessage) {
        if (!app.launcher.want) app.launcher.toggle();
        return 0;
    }
    switch (m) {
    case WM_HOTKEY: app.launcher.toggle(); return 0;
    case WM_FOUND:
        if (w == 1) app.launcher.take();
        if (w == 2 && app.launcher.want && !app.launcher.query.empty()) app.launcher.filter();
        app.launcher.dirty = true;
        return 0;
    case WM_TRAY:
        // The click on the icon has already closed the window, as every click elsewhere does. It should stay closed then.
        if (l == WM_LBUTTONUP && !app.launcher.want && GetTickCount64() - app.launcher.shut > 400) app.launcher.toggle();
        if (l == WM_RBUTTONUP) trayMenu();
        return 0;
    case WM_TIMER: app.listen(); return 0;
    case WM_DISPLAYCHANGE: app.launcher.close(), app.settings.close(); return 0;
    case WM_CLOSE: DestroyWindow(h); return 0;
    case WM_DESTROY:
        trayIcon(NIM_DELETE);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
static int run(bool quiet) {
    showMessage = RegisterWindowMessageW(L"WinGlassShow");
    taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    CreateMutexW(nullptr, FALSE, L"Local\\WinGlass");
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        if (FindWindowW(L"WinGlassBar", nullptr)) {
            MessageBoxW(nullptr, L"The older WinGlass with the taskbar is still running. Right-click its clock, choose Quit, and start this one again.", L"WinGlass", MB_ICONINFORMATION);
        } else if (HWND other = FindWindowW(L"WinGlassHost", nullptr)) {
            DWORD pid = 0;
            GetWindowThreadProcessId(other, &pid);
            AllowSetForegroundWindow(pid);
            if (!quiet) PostMessageW(other, showMessage, 0, 0);
        }
        return 0;
    }
    app.set.load();
    loadPins();
    HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, __uuidof(IWICImagingFactory), app.wic.pv());
    if (SUCCEEDED(hr)) hr = app.paint.init();
    if (SUCCEEDED(hr)) hr = app.gfx.init();
    WNDCLASSEXW c{};
    c.cbSize = sizeof c;
    c.lpfnWndProc = hostProc;
    c.hInstance = app.inst;
    c.lpszClassName = L"WinGlassHost";
    RegisterClassExW(&c);
    app.host = CreateWindowExW(WS_EX_TOOLWINDOW, c.lpszClassName, L"WinGlass host", WS_POPUP, 0, 0, 10, 10, nullptr, nullptr, app.inst, nullptr);
    if (!app.host || !app.launcher.create(L"WinGlass") || !app.settings.create(L"WinGlass settings")) hr = FAILED(hr) ? hr : E_FAIL;
    if (FAILED(hr)) {
        wchar_t t[96];
        wsprintfW(t, L"WinGlass could not start its graphics (error 0x%08X).", (unsigned)hr);
        MessageBoxW(nullptr, t, L"WinGlass", MB_ICONERROR);
        return 1;
    }
    wallpaperChanged();
    app.palette = wallpaperColours(app.wic.p);
    app.style();
    if (autostart()) setAutostart(true); // the program may have been moved
    trayIcon(NIM_ADD);
    app.listen();
    app.launcher.scan();
    if (app.taken) {
        std::wstring name = SHORTCUTS[app.set.shortcut].name;
        trayIcon(NIM_MODIFY, (name + L" belongs to another program, for example Copilot, PowerToys or ChatGPT. Change it there, or choose another shortcut in the settings of WinGlass.").c_str());
    }
    if (!quiet) app.launcher.toggle();

    LARGE_INTEGER hz, was, now;
    QueryPerformanceFrequency(&hz);
    QueryPerformanceCounter(&was);
    bool moving = false;
    for (MSG m;;) {
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
            if (m.message == WM_QUIT) return 0;
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
        if (app.lost) app.graphics();
        Panel *a = &app.launcher, *b = &app.settings;
        if (!moving && !a->dirty && !b->dirty) {
            WaitMessage(); // nothing moves, nothing runs
            continue;
        }
        QueryPerformanceCounter(&now);
        // After a rest there is no "last frame" to measure from.
        float dt = moving ? std::min(.05f, (float)(now.QuadPart - was.QuadPart) / hz.QuadPart) : 1 / 120.f;
        was = now;
        moving = a->step(dt);
        moving |= b->step(dt);
        // One window waits for the screen, whatever its refresh rate. Waiting for both would add up.
        bool two = b->dirty, any = a->dirty || two;
        a->draw(!two);
        b->draw(true);
        if (moving && !any) DwmFlush();
    }
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR line, int) {
    app.inst = inst;
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1;
    // The process ends here; Windows cleans up faster and more safely than we could.
    ExitProcess(run(wcsstr(line, L"--quiet") != nullptr));
}
