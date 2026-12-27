// WinGlass: a glass taskbar for Windows 11.
#include "paint.h"
#include "taskbar.h"
#include <algorithm>
#include <d2d1_1.h>
#include <d3d11.h>
#include <dcomp.h>
#include <dwmapi.h>
#include <dxgi1_2.h>
#include <shlobj.h>

// ---- settings

std::wstring settingsFile() {
    static std::wstring f = [] {
        wchar_t* p = nullptr;
        std::wstring dir;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &p))) dir = std::wstring(p) + L"\\WinGlass";
        CoTaskMemFree(p);
        CreateDirectoryW(dir.c_str(), nullptr);
        return dir + L"\\winglass.ini";
    }();
    return f;
}
int readInt(const wchar_t* key, int fallback) {
    wchar_t b[32];
    GetPrivateProfileStringW(L"winglass", key, L"", b, 32, settingsFile().c_str());
    return *b ? _wtoi(b) : fallback;
}
void writeInt(const wchar_t* key, int v) { WritePrivateProfileStringW(L"winglass", key, std::to_wstring(v).c_str(), settingsFile().c_str()); }

// ---- the window

static const UINT WM_APPBAR = WM_APP + 1, WM_REFRESH = WM_APP + 2;
enum { TICK = 1, SETTLE = 2 };
enum { M_REPLACE = 1, M_GLASS = 10, M_AUTOSTART = 20, M_QUIT, M_NEW, M_CLOSE };
static const wchar_t RUN[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";

struct Bar {
    HWND hwnd = nullptr;
    Settings set;
    Scene scene;
    Painter paint;
    float scale = 1;
    int swapW = 0, swapH = 0;
    bool away = false;  // a full-screen program is in front
    bool docked = false; // Windows keeps other windows off our strip
    bool dirty = true;
    UINT taskbarCreated = 0;
    RECT last{};

    Com<IWICImagingFactory> wic;
    Com<ID2D1Factory1> d2d;
    Com<ID3D11Device> d3d;
    Com<ID2D1DeviceContext> dc;
    Com<IDXGISwapChain1> swap;
    Com<ID2D1Bitmap1> target;
    Com<IDCompositionDevice> comp;
    Com<IDCompositionTarget> compTarget;
    Com<IDCompositionVisual> visual;

    int px(float v) const { return (int)std::lround(v * scale); }
    int iconPx() const { return px(ICON * 1.34f); }

    HRESULT graphics();
    void frame(float dt);
    void placeWindow();
    void glass();
    void dock(bool on);
    void setReplace(bool on);
    void checkFullscreen();
    void refresh();
    void click(int what);
    void menu(int what);
};
static Bar bar;

HRESULT Bar::graphics() {
    for (auto& a : scene.apps) a.bitmap.reset();
    target.reset(); dc.reset(); visual.reset(); compTarget.reset(); comp.reset(); swap.reset(); d3d.reset();
    HRESULT hr = E_FAIL;
    for (auto type : {D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP})
        if (SUCCEEDED(hr = D3D11CreateDevice(nullptr, type, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION, d3d.put(), nullptr, nullptr))) break;
    if (FAILED(hr)) return hr;
    Com<IDXGIDevice1> dxgi;
    Com<IDXGIAdapter> adapter;
    Com<IDXGIFactory2> factory;
    Com<ID2D1Device> device;
    if (FAILED(hr = d3d->QueryInterface(__uuidof(IDXGIDevice1), dxgi.pv())) || FAILED(hr = dxgi->GetAdapter(adapter.put())) ||
        FAILED(hr = adapter->GetParent(__uuidof(IDXGIFactory2), factory.pv()))) return hr;
    dxgi->SetMaximumFrameLatency(1);
    if (FAILED(hr = d2d->CreateDevice(dxgi.p, device.put())) || FAILED(hr = device->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, dc.put()))) return hr;

    // As wide as the screen once and for all: the bar can grow without new buffers.
    MONITORINFO m{sizeof m};
    GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTOPRIMARY), &m);
    swapW = m.rcMonitor.right - m.rcMonitor.left;
    swapH = px(BAR_H);
    DXGI_SWAP_CHAIN_DESC1 d{};
    d.Width = swapW;
    d.Height = swapH;
    d.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    d.SampleDesc.Count = 1;
    d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    d.BufferCount = 2;
    d.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    d.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;
    if (FAILED(hr = factory->CreateSwapChainForComposition(d3d.p, &d, nullptr, swap.put()))) return hr;
    if (FAILED(hr = DCompositionCreateDevice(dxgi.p, __uuidof(IDCompositionDevice), comp.pv())) || FAILED(hr = comp->CreateTargetForHwnd(hwnd, TRUE, compTarget.put())) ||
        FAILED(hr = comp->CreateVisual(visual.put()))) return hr;
    visual->SetContent(swap.p);
    compTarget->SetRoot(visual.p);
    if (FAILED(hr = comp->Commit())) return hr;

    Com<IDXGISurface> surface;
    if (FAILED(hr = swap->GetBuffer(0, __uuidof(IDXGISurface), surface.pv()))) return hr;
    D2D1_BITMAP_PROPERTIES1 p{};
    p.pixelFormat = {DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED};
    p.dpiX = p.dpiY = 96;
    p.bitmapOptions = D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW;
    if (FAILED(hr = dc->CreateBitmapFromDxgiSurface(surface.p, &p, target.put()))) return hr;
    dc->SetTarget(target.p);
    dc->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE); // coloured edges look wrong on glass
    return S_OK;
}

void Bar::frame(float dt) {
    if (scene.inside) {
        // The bar may have moved under a resting pointer.
        POINT p;
        GetCursorPos(&p);
        ScreenToClient(hwnd, &p);
        scene.mouseX = p.x / scale;
    }
    scene.step(dt);
    placeWindow();
    if (!dc) return;
    SYSTEMTIME now;
    GetLocalTime(&now);
    dc->BeginDraw();
    dc->SetTransform(D2D1::Matrix3x2F::Identity());
    dc->Clear(D2D1::ColorF(0.f, 0.f, 0.f, 0.f));
    dc->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale));
    paint.draw(dc.p, scene, now);
    HRESULT hr = dc->EndDraw();
    if (SUCCEEDED(hr)) hr = swap->Present(1, 0); // waits for the screen, whatever its refresh rate
    if (FAILED(hr)) graphics(); // the graphics driver was reset
}

void Bar::placeWindow() {
    MONITORINFO m{sizeof m};
    GetMonitorInfoW(MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY), &m);
    int w = std::min(px(std::max(scene.width.x, 60.f)), swapW ? swapW : 99999), h = px(BAR_H);
    int x = (m.rcMonitor.left + m.rcMonitor.right - w) / 2;
    int bottom = set.replace ? m.rcMonitor.bottom : m.rcWork.bottom;
    RECT r{x, bottom - h - px(8), x + w, bottom - px(8)};
    if (EqualRect(&r, &last)) return;
    last = r;
    SetWindowPos(hwnd, HWND_TOPMOST, r.left, r.top, w, h, SWP_NOACTIVATE | SWP_NOCOPYBITS);
}

void Bar::glass() {
    // The first two styles use a call that Microsoft does not document, but its own shell depends on.
    struct Accent { int state, flags; DWORD colour; int animation; };
    struct Data { int attribute; void* data; SIZE_T size; };
    using Set = BOOL(WINAPI*)(HWND, Data*);
    static auto call = reinterpret_cast<Set>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetWindowCompositionAttribute")));
    // 4 acrylic, 3 plain blur, 0 off. The colour is alpha, blue, green, red.
    Accent a{set.glass == 0 ? 4 : set.glass == 1 ? 3 : 0, 0, set.glass == 0 ? 0x66201C1Cu : 0x30201C1Cu, 0};
    Data d{19, &a, sizeof a};
    if (call) call(hwnd, &d);
    MARGINS all{-1, -1, -1, -1};
    DwmExtendFrameIntoClientArea(hwnd, &all);
    DWORD v = 1;
    DwmSetWindowAttribute(hwnd, 20, &v, sizeof v); // dark
    v = 2;
    DwmSetWindowAttribute(hwnd, 33, &v, sizeof v); // round corners
    v = 0xFFFFFFFE;
    DwmSetWindowAttribute(hwnd, 34, &v, sizeof v); // no border: we draw our own
    v = set.glass == 2 ? 3 : 1;
    DwmSetWindowAttribute(hwnd, 38, &v, sizeof v); // the material of Windows 11
}

void Bar::dock(bool on) {
    APPBARDATA d{};
    d.cbSize = sizeof d;
    d.hWnd = hwnd;
    d.uCallbackMessage = WM_APPBAR;
    if (on) {
        if (!docked) SHAppBarMessage(ABM_NEW, &d);
        MONITORINFO m{sizeof m};
        GetMonitorInfoW(MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY), &m);
        d.uEdge = ABE_BOTTOM;
        d.rc = m.rcMonitor;
        d.rc.top = d.rc.bottom - px(BAR_H + 16);
        SHAppBarMessage(ABM_SETPOS, &d);
    } else if (docked) {
        SHAppBarMessage(ABM_REMOVE, &d);
    }
    docked = on;
}
void Bar::setReplace(bool on) {
    set.replace = on;
    if (on) {
        // Without its watcher the taskbar is not touched.
        startWatcher();
        hideTaskbar();
    } else {
        restoreTaskbar();
    }
    dock(on);
    writeInt(L"replace", on);
    dirty = true;
}
void Bar::checkFullscreen() {
    HWND f = GetForegroundWindow();
    bool full = false;
    if (f && f != hwnd) {
        wchar_t c[64] = L"";
        GetClassNameW(f, c, 64);
        RECT r;
        MONITORINFO m{sizeof m};
        GetWindowRect(f, &r);
        HMONITOR mon = MonitorFromWindow(f, MONITOR_DEFAULTTONEAREST);
        GetMonitorInfoW(mon, &m);
        full = mon == MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY) && lstrcmpW(c, L"Progman") && lstrcmpW(c, L"WorkerW") && !(GetWindowLongPtrW(f, GWL_STYLE) & WS_CAPTION) &&
               r.left <= m.rcMonitor.left && r.top <= m.rcMonitor.top && r.right >= m.rcMonitor.right && r.bottom >= m.rcMonitor.bottom &&
               lstrcmpW(c, L"Windows.UI.Core.CoreWindow") && lstrcmpW(c, L"XamlExplorerHostIslandWindow");
    }
    if (full != away) {
        away = full;
        ShowWindow(hwnd, full ? SW_HIDE : SW_SHOWNA);
    }
}
void Bar::refresh() {
    HWND f = GetForegroundWindow();
    if (f != hwnd && f != scene.front) scene.front = f, dirty = true;
    if (refreshApps(scene.apps, hwnd, wic.p, iconPx())) dirty = true;
}

static void combo(WORD key) {
    INPUT i[4]{};
    for (auto& k : i) k.type = INPUT_KEYBOARD;
    i[0].ki.wVk = i[3].ki.wVk = VK_LWIN;
    i[1].ki.wVk = i[2].ki.wVk = key;
    i[2].ki.dwFlags = i[3].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(4, i, sizeof(INPUT));
}
void Bar::click(int what) {
    if (what == Scene::START) {
        INPUT i[2]{};
        i[0].type = i[1].type = INPUT_KEYBOARD;
        i[0].ki.wVk = i[1].ki.wVk = VK_LWIN;
        i[1].ki.dwFlags = KEYEVENTF_KEYUP;
        SendInput(2, i, sizeof(INPUT));
    } else if (what == Scene::QUICK) {
        combo('A');
    } else if (what == Scene::CLOCK) {
        combo('N');
    } else if (what >= 0 && what < (int)scene.apps.size()) {
        App& a = scene.apps[what];
        if (a.windows.empty()) a.hop.v = 190;
        showApp(a, scene.front);
    }
}
static bool autostart() { return RegGetValueW(HKEY_CURRENT_USER, RUN, L"WinGlass", RRF_RT_REG_SZ, nullptr, nullptr, nullptr) == ERROR_SUCCESS; }
static void setAutostart(bool on) {
    if (!on) {
        RegDeleteKeyValueW(HKEY_CURRENT_USER, RUN, L"WinGlass");
        return;
    }
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    std::wstring v = L"\"" + std::wstring(exe) + L"\"";
    RegSetKeyValueW(HKEY_CURRENT_USER, RUN, L"WinGlass", REG_SZ, v.c_str(), (DWORD)(v.size() + 1) * 2);
}
void Bar::menu(int what) {
    bool app = what >= 0 && what < (int)scene.apps.size();
    std::wstring key = app ? scene.apps[what].key : L"";
    HMENU m = CreatePopupMenu();
    if (app) {
        AppendMenuW(m, MF_STRING, M_NEW, (L"Open " + scene.apps[what].name).c_str());
        if (!scene.apps[what].windows.empty()) AppendMenuW(m, MF_STRING, M_CLOSE, scene.apps[what].windows.size() > 1 ? L"Close all windows" : L"Close window");
    } else {
        AppendMenuW(m, MF_STRING | (set.replace ? MF_CHECKED : 0), M_REPLACE, L"Hide the Windows taskbar");
        HMENU g = CreatePopupMenu();
        const wchar_t* names[] = {L"Frosted", L"Clear", L"Windows 11 material"};
        for (int i = 0; i < 3; i++) AppendMenuW(g, MF_STRING | (set.glass == i ? MF_CHECKED : 0), M_GLASS + i, names[i]);
        AppendMenuW(m, MF_POPUP, reinterpret_cast<UINT_PTR>(g), L"Glass");
        AppendMenuW(m, MF_STRING | (autostart() ? MF_CHECKED : 0), M_AUTOSTART, L"Start with Windows");
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(m, MF_STRING, M_QUIT, L"Quit WinGlass");
    }
    POINT p;
    GetCursorPos(&p);
    SetForegroundWindow(hwnd); // or the menu would not close when clicking elsewhere
    int r = TrackPopupMenu(m, TPM_RETURNCMD | TPM_BOTTOMALIGN | TPM_CENTERALIGN, p.x, last.top - px(6), 0, hwnd, nullptr);
    DestroyMenu(m);
    // The list may have changed while the menu was open.
    auto it = std::find_if(scene.apps.begin(), scene.apps.end(), [&](const App& a) { return a.key == key; });
    if (r == M_REPLACE) setReplace(!set.replace);
    else if (r >= M_GLASS && r < M_GLASS + 3) writeInt(L"glass", set.glass = r - M_GLASS), glass();
    else if (r == M_AUTOSTART) setAutostart(!autostart());
    else if (r == M_QUIT) DestroyWindow(hwnd);
    else if (r == M_NEW && it != scene.apps.end()) it->hop.v = 190, startApp(*it);
    else if (r == M_CLOSE && it != scene.apps.end()) closeApp(*it);
    dirty = true;
}

static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == bar.taskbarCreated && m) {
        // Explorer has started again and knows nothing of us.
        bar.docked = false;
        if (bar.set.replace) hideTaskbar(), bar.dock(true);
        return 0;
    }
    switch (m) {
    case WM_NCCALCSIZE: return 0;
    case WM_NCACTIVATE: return DefWindowProcW(h, m, TRUE, -1); // the material fades on inactive windows
    case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
    case WM_ERASEBKGND: return 1;
    case WM_MOUSEMOVE: {
        if (!bar.scene.inside) {
            TRACKMOUSEEVENT t{sizeof t, TME_LEAVE, h, 0};
            TrackMouseEvent(&t);
        }
        bar.scene.inside = true;
        bar.scene.mouseX = GET_X_LPARAM(l) / bar.scale;
        bar.dirty = true;
        return 0;
    }
    case WM_MOUSELEAVE:
        bar.scene.inside = false;
        bar.scene.pressed = Scene::NONE;
        bar.dirty = true;
        return 0;
    case WM_LBUTTONDOWN:
        bar.scene.pressed = bar.scene.hit(GET_X_LPARAM(l) / bar.scale);
        bar.dirty = true;
        return 0;
    case WM_LBUTTONUP: {
        int on = bar.scene.hit(GET_X_LPARAM(l) / bar.scale);
        if (on != Scene::NONE && on == bar.scene.pressed) bar.click(on);
        bar.scene.pressed = Scene::NONE;
        bar.dirty = true;
        return 0;
    }
    case WM_MBUTTONUP: {
        int on = bar.scene.hit(GET_X_LPARAM(l) / bar.scale);
        if (on >= 0) bar.scene.apps[on].hop.v = 190, startApp(bar.scene.apps[on]), bar.dirty = true;
        return 0;
    }
    case WM_RBUTTONUP: bar.menu(bar.scene.hit(GET_X_LPARAM(l) / bar.scale)); return 0;
    case WM_REFRESH: SetTimer(h, SETTLE, 40, nullptr); return 0;
    case WM_TIMER:
        if (w == SETTLE) KillTimer(h, SETTLE);
        bar.refresh();
        bar.checkFullscreen();
        if (w == TICK) {
            if (bar.set.replace) hideTaskbar(); // Explorer shows it again now and then
            bar.dirty = true;                   // the clock
        }
        return 0;
    case WM_DISPLAYCHANGE:
    case WM_DPICHANGED:
        bar.scale = GetDpiForWindow(h) / 96.f;
        bar.graphics();
        if (bar.docked) bar.dock(true);
        bar.last = {};
        bar.dirty = true;
        return 0;
    case WM_SETTINGCHANGE: bar.dirty = true; return 0;
    case WM_ENDSESSION:
        if (w) restoreTaskbar();
        return 0;
    case WM_DESTROY:
        bar.dock(false);
        restoreTaskbar();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
static void CALLBACK noticed(HWINEVENTHOOK, DWORD, HWND w, LONG object, LONG, DWORD, DWORD) {
    if (object == OBJID_WINDOW && w && w != bar.hwnd && bar.hwnd) PostMessageW(bar.hwnd, WM_REFRESH, 0, 0);
}

// ---- a picture of the bar, for tests and the README

static int shot(const wchar_t* path) {
    Com<IWICImagingFactory> wic;
    Com<ID2D1Factory> d2d;
    Com<IWICBitmap> bmp;
    Com<ID2D1RenderTarget> rt;
    Painter p;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, __uuidof(IWICImagingFactory), wic.pv())) ||
        FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, d2d.put())) || FAILED(p.init())) return 2;
    Scene s;
    const wchar_t* names[] = {L"Browser", L"Files", L"Music", L"Editor", L"Game", L"Chat"};
    for (int i = 0; i < 6; i++) {
        App a;
        a.key = a.name = names[i];
        a.pinned = true;
        a.size.jump(1);
        if (i % 2 == 0 || i == 3) a.windows.push_back(reinterpret_cast<HWND>((INT_PTR)(i + 1)));
        s.apps.push_back(a);
    }
    s.front = reinterpret_cast<HWND>((INT_PTR)3);
    for (int i = 0; i < 120; i++) s.step(1 / 60.f);
    s.inside = true;
    s.mouseX = s.apps[2].x + 6;
    for (int i = 0; i < 60; i++) s.step(1 / 60.f);
    const float k = 2, pad = 24;
    UINT w = (UINT)((s.width.x + pad * 2) * k), h = (UINT)((BAR_H + pad * 2) * k);
    if (FAILED(wic->CreateBitmap(w, h, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, bmp.put())) ||
        FAILED(d2d->CreateWicBitmapRenderTarget(bmp.p, D2D1::RenderTargetProperties(), rt.put()))) return 3;
    rt->BeginDraw();
    rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    Com<ID2D1GradientStopCollection> g;
    Com<ID2D1LinearGradientBrush> l;
    D2D1_GRADIENT_STOP st[] = {{0, D2D1::ColorF(0x1B2A6B)}, {.5f, D2D1::ColorF(0x7A3FA0)}, {1, D2D1::ColorF(0xE0705A)}};
    rt->CreateGradientStopCollection(st, 3, g.put());
    rt->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties({0, 0}, {(float)w, (float)h}), g.p, l.put());
    rt->FillRectangle(D2D1::RectF(0, 0, (float)w, (float)h), l.p);
    rt->SetTransform(D2D1::Matrix3x2F::Translation(pad, pad) * D2D1::Matrix3x2F::Scale(k, k));
    Com<ID2D1SolidColorBrush> tint;
    rt->CreateSolidColorBrush(D2D1::ColorF(0x1C1C20, .4f), tint.put());
    rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(0, 0, s.width.x, BAR_H), 8, 8), tint.p);
    SYSTEMTIME now{2027, 1, 5, 1, 9, 41, 0, 0};
    p.draw(rt.p, s, now);
    if (FAILED(rt->EndDraw())) return 4;
    Com<IWICStream> out;
    Com<IWICBitmapEncoder> e;
    Com<IWICBitmapFrameEncode> f;
    WICPixelFormatGUID fmt = GUID_WICPixelFormat32bppBGRA;
    bool ok = SUCCEEDED(wic->CreateStream(out.put())) && SUCCEEDED(out->InitializeFromFilename(path, GENERIC_WRITE)) &&
              SUCCEEDED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, e.put())) && SUCCEEDED(e->Initialize(out.p, WICBitmapEncoderNoCache)) &&
              SUCCEEDED(e->CreateNewFrame(f.put(), nullptr)) && SUCCEEDED(f->Initialize(nullptr)) && SUCCEEDED(f->SetSize(w, h)) &&
              SUCCEEDED(f->SetPixelFormat(&fmt)) && SUCCEEDED(f->WriteSource(bmp.p, nullptr)) && SUCCEEDED(f->Commit()) && SUCCEEDED(e->Commit());
    return ok ? 0 : 5;
}

static int run(HINSTANCE inst) {
    HANDLE one = CreateMutexW(nullptr, FALSE, L"Local\\WinGlass");
    if (GetLastError() == ERROR_ALREADY_EXISTS) return 0;
    restoreTaskbar(); // left over from a copy that died together with its watcher
    bar.set.glass = std::clamp(readInt(L"glass", 0), 0, 2);
    bar.taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");

    WNDCLASSEXW c{sizeof c};
    c.lpfnWndProc = proc;
    c.hInstance = inst;
    c.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    c.lpszClassName = L"WinGlassBar";
    RegisterClassExW(&c);
    bar.hwnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_NOREDIRECTIONBITMAP, c.lpszClassName, L"WinGlass", WS_POPUP, 0, 0, 100, 56, nullptr, nullptr, inst, nullptr);
    if (!bar.hwnd) return 1;
    bar.scale = GetDpiForWindow(bar.hwnd) / 96.f;
    HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, __uuidof(IWICImagingFactory), bar.wic.pv());
    if (SUCCEEDED(hr)) hr = D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory1), nullptr, bar.d2d.pv());
    if (SUCCEEDED(hr)) hr = bar.paint.init();
    if (SUCCEEDED(hr)) hr = bar.graphics();
    if (FAILED(hr)) {
        wchar_t t[96];
        wsprintfW(t, L"WinGlass could not start its graphics (error 0x%08X).", (unsigned)hr);
        if (!GetEnvironmentVariableW(L"WINGLASS_TEST", nullptr, 0)) MessageBoxW(nullptr, t, L"WinGlass", MB_ICONERROR);
        return 1;
    }
    bar.glass();
    SendMessageW(bar.hwnd, WM_NCACTIVATE, TRUE, 0);
    bar.scene.apps = pinnedApps(bar.wic.p, bar.iconPx());
    bar.refresh();
    if (readInt(L"replace", 0)) bar.setReplace(true);
    bar.scene.width.x = 180;
    bar.placeWindow();
    ShowWindow(bar.hwnd, SW_SHOWNA);
    SetTimer(bar.hwnd, TICK, 1000, nullptr);
    HWINEVENTHOOK hooks[] = {
        SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr, noticed, 0, 0, WINEVENT_OUTOFCONTEXT),
        SetWinEventHook(EVENT_OBJECT_DESTROY, EVENT_OBJECT_HIDE, nullptr, noticed, 0, 0, WINEVENT_OUTOFCONTEXT),
    };

    LARGE_INTEGER hz, was, now;
    QueryPerformanceFrequency(&hz);
    QueryPerformanceCounter(&was);
    bool moving = false;
    for (MSG m;;) {
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
            if (m.message == WM_QUIT) {
                for (auto h : hooks) if (h) UnhookWinEvent(h);
                CloseHandle(one);
                return 0;
            }
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
        if ((moving || bar.dirty) && !bar.away) {
            QueryPerformanceCounter(&now);
            // After a rest there is no "last frame" to measure from.
            float dt = moving ? std::min(.05f, (float)(now.QuadPart - was.QuadPart) / hz.QuadPart) : 1 / 120.f;
            was = now;
            bar.dirty = false;
            bar.frame(dt);
            moving = !bar.scene.still();
        } else {
            moving = false;
            WaitMessage(); // nothing moves, nothing runs
        }
    }
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int) {
    int n = 0, r;
    PWSTR* arg = CommandLineToArgvW(GetCommandLineW(), &n);
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1;
    if (n > 2 && !lstrcmpW(arg[1], L"--watch")) watch((DWORD)_wtoi(arg[2])), r = 0;
    else if (n > 1 && !lstrcmpW(arg[1], L"--restore")) restoreTaskbar(), r = 0;
    else if (n > 2 && !lstrcmpW(arg[1], L"--shot")) r = shot(arg[2]);
    else r = run(inst);
    // The process ends here; Windows cleans up faster and more safely than we could.
    ExitProcess(r);
}
