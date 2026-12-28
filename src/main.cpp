// WinGlass: a glass taskbar for Windows 11.
#include "app.h"
#include "taskbar.h"
#include <algorithm>
#include <dwmapi.h>
#include <shlobj.h>

Shared app;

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

template <class S, class B, class F> static void eachSetting(S& s, B flag, F number) {
    flag(L"replace", s.replace);
    flag(L"allScreens", s.allScreens);
    flag(L"wallpaper", s.wallpaper);
    flag(L"stats", s.stats);
    flag(L"claude", s.claude);
    flag(L"appsButton", s.appsButton);
    flag(L"tray", s.tray);
    flag(L"ownStart", s.ownStart);
    flag(L"winKey", s.winKey);
    flag(L"ownQuick", s.ownQuick);
    flag(L"altTab", s.altTab);
    flag(L"updates", s.updates);
    number(L"size", s.size, .8f, 1.4f);
    number(L"tint", s.tint, 0.f, 1.f);
    number(L"bounce", s.bounce, 0.f, 1.f);
    number(L"magnify", s.magnify, 0.f, .5f);
}
void Settings::load() {
    glass = std::clamp(readInt(L"glass", glass), 0, 2);
    eachSetting(*this, [](const wchar_t* k, bool& v) { v = readInt(k, v) != 0; },
                [](const wchar_t* k, float& v, float lo, float hi) { v = std::clamp(readInt(k, (int)std::lround(v * 100)) / 100.f, lo, hi); });
}
void Settings::save() const {
    writeInt(L"glass", glass);
    eachSetting(*this, [](const wchar_t* k, const bool& v) { writeInt(k, v); }, [](const wchar_t* k, const float& v, float, float) { writeInt(k, (int)std::lround(v * 100)); });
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
    std::wstring v = L"\"" + std::wstring(exe) + L"\"";
    RegSetKeyValueW(HKEY_CURRENT_USER, RUN, L"WinGlass", REG_SZ, v.c_str(), (DWORD)(v.size() + 1) * 2);
}
void sendKey(WORD key) {
    INPUT i[4]{};
    UINT n = 0;
    auto add = [&](WORD k, bool up) {
        i[n].type = INPUT_KEYBOARD;
        i[n].ki.wVk = k;
        i[n].ki.dwExtraInfo = 0x57474C53; // ours: the listener for the Windows key lets it pass
        i[n++].ki.dwFlags = up ? KEYEVENTF_KEYUP : 0;
    };
    add(VK_LWIN, false);
    if (key) add(key, false), add(key, true);
    add(VK_LWIN, true);
    SendInput(n, i, sizeof(INPUT));
}

// ---- everything together

void Shared::style() {
    // The colour of the wallpaper only shines through; the glass stays dark enough to read on.
    Rgb plain{.11f, .11f, .125f}, t = set.wallpaper ? palette.tint : plain, a = set.wallpaper ? palette.accent : Rgb{1, 1, 1};
    paint.r.to = a.r, paint.g.to = a.g, paint.b.to = a.b;
    for (auto& b : bars) glass(b->hwnd, set.glass, t, set.tint);
    // Panels carry text and need more cover.
    float more = std::min(1.f, set.tint + .25f);
    glass(preview.hwnd, set.glass, t, more);
    for (Panel* p : panels()) glass(p->hwnd, set.glass, t, more);
    dirty = true;
}
void Shared::readings() {
    Readings r = lastReading();
    for (auto& b : bars) {
        std::vector<std::wstring> was, is;
        for (auto& g : b->scene.gauges) was.push_back(g.text);
        b->scene.read(r, set.stats, set.claude);
        for (auto& g : b->scene.gauges) is.push_back(g.text);
        if (was != is) b->dirty = true;
    }
}
void Shared::closePanels(const Panel* but) {
    for (Panel* p : panels()) if (p != but && p->want) p->close();
}
void Shared::trays() {
    icons = set.tray ? trayIcons() : std::vector<TrayIcon>{};
    for (auto& b : bars) {
        std::vector<Kept> now;
        for (auto& key : kept)
            for (auto& i : icons) {
                if (i.key != key) continue;
                Kept k;
                for (auto& o : b->scene.tray) if (o.key == key && o.serial == i.serial) k = o;
                k.key = key;
                k.serial = i.serial;
                k.icon = i.icon;
                now.push_back(k);
                break;
            }
        auto& was = b->scene.tray;
        bool same = was.size() == now.size() && b->scene.chevron != icons.empty() && std::equal(was.begin(), was.end(), now.begin(), [](const Kept& x, const Kept& y) { return x.key == y.key && x.serial == y.serial; });
        was.swap(now);
        b->scene.chevron = !icons.empty();
        if (!same) b->dirty = true;
    }
    if (tray.want) tray.update();
    // For the tests: what is there, one line each.
    if (GetEnvironmentVariableW(L"WINGLASS_TEST", nullptr, 0)) {
        if (FILE* f = _wfopen(dataFile(L"trays.txt").c_str(), L"w")) {
            for (auto& i : icons) fwprintf(f, L"%ls|%ls\n", i.key.c_str(), i.tip.c_str());
            fclose(f);
        }
    }
}
void Shared::keepTray(const std::wstring& key) {
    auto it = std::find(kept.begin(), kept.end(), key);
    if (it != kept.end()) kept.erase(it);
    else kept.push_back(key);
    std::wstring all;
    for (auto& k : kept) all += k + L"|";
    WritePrivateProfileStringW(L"winglass", L"kept", all.c_str(), dataFile(L"winglass.ini").c_str());
    trays();
}
void Shared::apply() {
    Spring::bounce = set.bounce;
    sensePc(set.stats);
    listenForKeys(set.winKey && set.ownStart, set.altTab);
    listenForTray(set.tray, host, WM_TRAY);
    trays();
    readings();
    style();
}
void Shared::setReplace(bool on) {
    set.replace = on;
    if (on) {
        // Without its watcher the taskbar is not touched.
        startWatcher();
        hideTaskbar();
    } else {
        restoreTaskbar();
    }
    for (auto& b : bars) b->dock(on);
    dirty = true;
}
void Shared::refresh() {
    auto open = openWindows();
    for (auto& b : bars) {
        b->refresh(open);
        // The highest window on this screen decides, so a game on one keeps its screen while you work on the other.
        bool full = false;
        for (auto& o : open) {
            if (IsIconic(o.window) || MonitorFromWindow(o.window, MONITOR_DEFAULTTONEAREST) != b->monitor) continue;
            RECT r;
            GetWindowRect(o.window, &r);
            full = (GetWindowLongPtrW(o.window, GWL_STYLE) & WS_CAPTION) != WS_CAPTION && r.left <= b->area.left && r.top <= b->area.top && r.right >= b->area.right && r.bottom >= b->area.bottom;
            break;
        }
        b->setAway(full);
        if (b->monitor == MonitorFromWindow(GetForegroundWindow(), MONITOR_DEFAULTTOPRIMARY)) inGame(full);
    }
}
void Shared::scroll(int steps) {
    float level;
    bool muted;
    if (!changeVolume(steps * .02f, level, muted)) return;
    for (auto& b : bars) {
        auto& s = b->scene;
        if (s.volumeA.x < .02f) s.volume.x = level - steps * .02f;
        s.volume.to = level;
        s.volumeA.to = 1;
        s.muted = muted;
        b->dirty = true;
    }
    SetTimer(host, QUIET, 1200, nullptr);
}
HRESULT Shared::graphics() {
    for (auto& b : bars) b->surface.drop();
    preview.surface.drop();
    for (Panel* p : panels()) p->surface.drop();
    for (auto& b : tray.bitmaps) b.reset();
    for (auto& t : switcher.tiles) t.bitmap.reset();
    for (auto& i : start.fileItems) i->bitmap.reset();
    for (auto& i : apps.fileItems) i->bitmap.reset();
    preview.bitmap.reset();
    for (auto& i : start.all) i->bitmap.reset();
    return gfx.init();
}
void Shared::screens() {
    rebuild = false;
    preview.hide();
    preview.a.jump(0);
    preview.step(0);
    closePanels();
    over = nullptr;
    for (Panel* p : panels()) p->forget();
    bars.clear();
    if (FAILED(graphics())) return;
    std::vector<HMONITOR> all{MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY)};
    if (set.allScreens)
        EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR m, HDC, LPRECT, LPARAM l) -> BOOL {
            auto& v = *reinterpret_cast<std::vector<HMONITOR>*>(l);
            if (m != v[0]) v.push_back(m);
            return TRUE;
        }, reinterpret_cast<LPARAM>(&all));
    float scale = 1;
    LONG widest = 0;
    for (HMONITOR m : all) {
        auto b = std::make_unique<Bar>();
        if (!b->create(m)) continue;
        scale = std::max(scale, b->dpi * 1.45f);
        widest = std::max(widest, b->area.right - b->area.left);
        bars.push_back(std::move(b));
    }
    if (widest) gfx.make(preview.surface, preview.hwnd, widest, (int)(180 * scale));
    refresh();
    readings();
    trays();
    for (auto& b : bars) b->scene.update = updateState().state == Update::Ready;
    if (set.replace) for (auto& b : bars) b->dock(true);
    style();
    for (auto& b : bars) {
        b->scene.width.x = 180;
        b->place();
        SendMessageW(b->hwnd, WM_NCACTIVATE, TRUE, 0);
        if (!b->away) ShowWindow(b->hwnd, SW_SHOWNA);
    }
}

static UINT taskbarCreated;
static LRESULT CALLBACK hostProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == taskbarCreated && m) {
        // Our own call for tray icons sounds the same. Only a new Explorer knows nothing of us.
        static HWND was;
        HWND now = windowsTray();
        bool same = now == was || !was;
        was = now;
        if (same) return 0;
        for (auto& b : app.bars) b->docked = false;
        if (app.set.replace) {
            hideTaskbar();
            for (auto& b : app.bars) b->dock(true);
        }
        return 0;
    }
    switch (m) {
    case WM_ICON:
        for (auto& b : app.bars) if (fillIcons(b->scene.apps)) b->dirty = true;
        app.switcher.icons();
        return 0;
    case WM_FRONT:
        // Whoever comes to the front is marked at once; what else has changed can wait a moment.
        for (auto& b : app.bars) if (b->scene.front != reinterpret_cast<HWND>(l)) b->scene.front = reinterpret_cast<HWND>(l), b->dirty = true;
        SetTimer(h, SETTLE, 40, nullptr);
        return 0;
    case WM_REFRESH: SetTimer(h, SETTLE, 40, nullptr); return 0;
    case WM_READING: app.readings(); return 0;
    case WM_FOUND:
        if (w == 1) app.start.take(), app.apps.take();
        if (w == 2) for (StartMenu* m : {&app.start, &app.apps}) if (m->want && !m->query.empty()) m->filter();
        app.start.dirty = app.apps.dirty = true;
        return 0;
    case WM_TRAY: app.trays(); return 0;
    case WM_QUICK:
        if (app.quick.want) app.quick.update();
        return 0;
    case WM_SWITCH: app.switcher.command((int)w); return 0;
    case WM_UPDATE: {
        auto u = updateState();
        for (auto& b : app.bars) b->scene.update = u.state == Update::Ready || u.state == Update::Fetching || u.state == Update::Fetched || (u.state == Update::Failed && b->scene.update), b->dirty = true;
        app.settings.dirty = true;
        if (u.state == Update::Fetched) DestroyWindow(h); // the rest happens when everything is put away
        return 0;
    }
    case WM_WINKEY:
        if (!app.bars.empty()) {
            // On the screen the pointer is on.
            POINT p;
            GetCursorPos(&p);
            Bar* b = app.bars[0].get();
            for (auto& o : app.bars) if (o->monitor == MonitorFromPoint(p, MONITOR_DEFAULTTONEAREST)) b = o.get();
            app.start.toggle(*b);
        }
        return 0;
    case WM_TIMER:
        if (w == QUIET) {
            KillTimer(h, w);
            for (auto& b : app.bars) b->scene.volumeA.to = 0, b->dirty = true;
        } else if (w == SWITCH) {
            KillTimer(h, w);
            app.switcher.appear();
        } else if (w == HOLD) {
            app.tray.watch();
        } else if (w == SURE) {
            KillTimer(h, w);
            app.start.sure = -1;
            app.start.dirty = true;
        } else {
            if (w == SETTLE) KillTimer(h, w);
            app.refresh();
        }
        if (w == TICK) {
            if (app.set.replace) hideTaskbar(); // Explorer shows it again now and then
            static bool test = GetEnvironmentVariableW(L"WINGLASS_TEST", nullptr, 0) != 0;
            if (test) writeInt(L"frames", (int)app.frames);
            if (app.quick.want) app.quick.update();
            if (app.switcher.ready && GetAsyncKeyState(VK_MENU) >= 0) {
                // Alt was let go where nobody could see it, on the lock screen for example.
                stopSwitching();
                app.switcher.command(Switcher::CANCEL);
            }
            static ULONGLONG looked;
            ULONGLONG t0 = GetTickCount64();
            if (!looked) looked = t0 - 86400000 + (GetEnvironmentVariableW(L"WINGLASS_TEST", nullptr, 0) ? 3000 : 30000);
            if (app.set.updates && t0 - looked > 86400000) looked = t0, lookForUpdate(h, WM_UPDATE);
            static int clean;
            if (clean < 20 && !(++clean % 5)) cleanUpdate();
            static WORD minute = 99;
            SYSTEMTIME t;
            GetLocalTime(&t);
            if (t.wMinute != minute) minute = t.wMinute, app.dirty = true;
            if (app.set.wallpaper && wallpaperChanged()) app.palette = wallpaperColours(app.wic.p), app.style();
            for (auto& b : app.bars) b->place(); // the free area may have changed
        }
        return 0;
    case WM_DISPLAYCHANGE: app.rebuild = true; return 0;
    case WM_ENDSESSION:
        if (w) restoreTaskbar();
        return 0;
    case WM_CLOSE: DestroyWindow(h); return 0;
    case WM_DESTROY:
        listenForTray(false, nullptr, 0);
        app.bars.clear();
        restoreTaskbar();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
static LRESULT CALLBACK previewProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    Preview& p = app.preview;
    HWND bar = app.over ? app.over->hwnd : nullptr;
    switch (m) {
    case WM_NCCALCSIZE: return 0;
    case WM_NCACTIVATE: return DefWindowProcW(h, m, TRUE, -1);
    case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
    case WM_ERASEBKGND: return 1;
    case WM_MOUSEMOVE: {
        TRACKMOUSEEVENT t{sizeof t, TME_LEAVE, h, 0};
        TrackMouseEvent(&t);
        if (bar) KillTimer(bar, UNHOVER);
        int on = p.hit(GET_X_LPARAM(l), GET_Y_LPARAM(l), nullptr);
        if (on != p.hover) p.hover = on, app.dirty = true;
        return 0;
    }
    case WM_MOUSELEAVE:
        p.hover = -1;
        app.dirty = true;
        if (bar) SetTimer(bar, UNHOVER, 220, nullptr);
        return 0;
    case WM_MBUTTONUP:
    case WM_LBUTTONUP: {
        bool close;
        int on = p.hit(GET_X_LPARAM(l), GET_Y_LPARAM(l), &close);
        if (on < 0) return 0;
        HWND v = p.tiles[on].window;
        if (close || m == WM_MBUTTONUP) {
            PostMessageW(v, WM_CLOSE, 0, 0);
        } else {
            if (IsIconic(v)) ShowWindowAsync(v, SW_RESTORE);
            SetForegroundWindow(v);
            p.hide();
            app.dirty = true;
        }
        return 0;
    }
    }
    return DefWindowProcW(h, m, w, l);
}
static void CALLBACK noticed(HWINEVENTHOOK, DWORD what, HWND w, LONG object, LONG, DWORD, DWORD) {
    if (object != OBJID_WINDOW || !w || !app.host) return;
    if (what == EVENT_OBJECT_SHOW && app.set.replace && w == windowsTray()) ShowWindowAsync(w, SW_HIDE);
    DWORD pid = 0;
    GetWindowThreadProcessId(w, &pid);
    if (pid != GetCurrentProcessId()) PostMessageW(app.host, what == EVENT_SYSTEM_FOREGROUND ? WM_FRONT : WM_REFRESH, 0, reinterpret_cast<LPARAM>(w));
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
        a.state = IconState::None;
        a.seen.jump(1);
        if (i % 2 == 0 || i == 3) a.windows.push_back(reinterpret_cast<HWND>((INT_PTR)(i + 1)));
        s.apps.push_back(a);
    }
    s.front = reinterpret_cast<HWND>((INT_PTR)3);
    Readings now_;
    now_.cpu = 12, now_.ram = 46, now_.gpu = 88, now_.gpuTemp = 61, now_.five = 42, now_.week = 18;
    s.read(now_, true, true);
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

// Are the soft edges of the icons in the notation Direct2D expects? No colour may be brighter than its opacity.
static int iconTest(const wchar_t* file) {
    Com<IWICImagingFactory> wic;
    FILE* f = _wfopen(file, L"w");
    if (!f || FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, __uuidof(IWICImagingFactory), wic.pv()))) return 1;
    wchar_t dir[MAX_PATH];
    GetWindowsDirectoryW(dir, MAX_PATH);
    for (const wchar_t* n : {L"\\explorer.exe", L"\\System32\\charmap.exe", L"\\System32\\mspaint.exe", L"\\System32\\Taskmgr.exe"}) {
        auto b = loadIcon(wic.p, std::wstring(dir) + n);
        UINT w = 0, h = 0;
        int soft = 0, bad = 0;
        if (b && SUCCEEDED(b->GetSize(&w, &h))) {
            std::vector<BYTE> p((size_t)w * h * 4);
            b->CopyPixels(nullptr, w * 4, (UINT)p.size(), p.data());
            for (size_t i = 0; i < p.size(); i += 4) soft += p[i + 3] > 0 && p[i + 3] < 255, bad += p[i] > p[i + 3] || p[i + 1] > p[i + 3] || p[i + 2] > p[i + 3];
        }
        fwprintf(f, L"%ls %ux%u soft=%d bad=%d\n", n, w, h, soft, bad);
    }
    fclose(f);
    return 0;
}
static HWND window(WNDPROC p, const wchar_t* name, const wchar_t* title, DWORD ex) {
    WNDCLASSEXW c{};
    c.cbSize = sizeof c;
    c.lpfnWndProc = p;
    c.hInstance = app.inst;
    c.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    c.lpszClassName = name;
    RegisterClassExW(&c);
    return CreateWindowExW(ex | WS_EX_TOOLWINDOW, name, title, WS_POPUP, 0, 0, 10, 10, nullptr, nullptr, app.inst, nullptr);
}
static int run() {
    HANDLE one = CreateMutexW(nullptr, FALSE, L"Local\\WinGlass");
    if (GetLastError() == ERROR_ALREADY_EXISTS) return 0;
    restoreTaskbar(); // left over from a copy that died together with its watcher
    app.set.load();
    app.size.jump(app.set.size);
    loadPins();
    taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, __uuidof(IWICImagingFactory), app.wic.pv());
    if (SUCCEEDED(hr)) hr = app.paint.init();
    if (SUCCEEDED(hr)) hr = app.gfx.init();
    app.host = window(hostProc, L"WinGlassHost", L"WinGlass host", 0);
    tellIcons(app.host, WM_ICON);
    app.preview.hwnd = window(previewProc, L"WinGlassPreview", L"WinGlass preview", WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_NOREDIRECTIONBITMAP);
    if (!app.host || !app.preview.hwnd || !app.start.create(L"WinGlass Start") || !app.apps.create(L"WinGlass Apps") || !app.tray.create(L"WinGlass tray icons") || !app.quick.create(L"WinGlass quick settings") || !app.switcher.create(L"WinGlass windows") || !app.settings.create(L"WinGlass settings")) hr = E_FAIL;
    if (SUCCEEDED(hr)) {
        wallpaperChanged();
        app.palette = wallpaperColours(app.wic.p);
        if (app.set.replace) app.setReplace(true);
        std::vector<wchar_t> k(8192);
        GetPrivateProfileStringW(L"winglass", L"kept", L"", k.data(), (DWORD)k.size(), dataFile(L"winglass.ini").c_str());
        for (std::wstring s = k.data(); !s.empty();) {
            size_t at = s.find(L'|');
            if (at == std::wstring::npos) break;
            app.kept.push_back(s.substr(0, at));
            s = s.substr(at + 1);
        }
        app.screens();
        if (app.bars.empty()) hr = E_FAIL;
    }
    if (FAILED(hr)) {
        restoreTaskbar();
        wchar_t t[96];
        wsprintfW(t, L"WinGlass could not start its graphics (error 0x%08X).", (unsigned)hr);
        if (!GetEnvironmentVariableW(L"WINGLASS_TEST", nullptr, 0)) MessageBoxW(nullptr, t, L"WinGlass", MB_ICONERROR);
        return 1;
    }
    app.apply();
    app.paint.r.jump(app.paint.r.to), app.paint.g.jump(app.paint.g.to), app.paint.b.jump(app.paint.b.to);
    SendMessageW(app.preview.hwnd, WM_NCACTIVATE, TRUE, 0);
    for (Panel* p : app.panels()) SendMessageW(p->hwnd, WM_NCACTIVATE, TRUE, 0);
    SetTimer(app.host, TICK, 1000, nullptr);
    sayReady();
    startSensing(app.host, WM_READING);
    app.start.scan();
    HWINEVENTHOOK hooks[] = {
        SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr, noticed, 0, 0, WINEVENT_OUTOFCONTEXT),
        SetWinEventHook(EVENT_OBJECT_DESTROY, EVENT_OBJECT_HIDE, nullptr, noticed, 0, 0, WINEVENT_OUTOFCONTEXT),
        SetWinEventHook(EVENT_SYSTEM_MOVESIZEEND, EVENT_SYSTEM_MOVESIZEEND, nullptr, noticed, 0, 0, WINEVENT_OUTOFCONTEXT),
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
                if (updateState().state == Update::Fetched) handOver();
                return 0;
            }
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
        if (app.rebuild) app.screens();
        bool work = moving || app.dirty;
        for (Panel* p : app.panels()) work |= p->dirty;
        for (auto& b : app.bars) work |= b->dirty && !b->away;
        if (!work) {
            WaitMessage(); // nothing moves, nothing runs
            continue;
        }
        QueryPerformanceCounter(&now);
        // After a rest there is no "last frame" to measure from.
        float dt = moving ? std::min(.05f, (float)(now.QuadPart - was.QuadPart) / hz.QuadPart) : 1 / 120.f;
        was = now;
        bool all = app.dirty;
        app.dirty = moving = false;
        for (Spring* s : {&app.paint.r, &app.paint.g, &app.paint.b}) {
            s->step(dt);
            if (!s->rest()) moving = all = true;
        }
        app.size.step(dt);
        if (!app.size.rest()) moving = all = true;
        else if (app.dockAgain) {
            app.dockAgain = false;
            for (auto& b : app.bars) if (b->docked) b->dock(true);
        }
        app.preview.step(dt);
        moving |= !app.preview.still();
        for (Panel* p : app.panels()) moving |= p->step(dt);
        if (!app.switcher.want && !app.switcher.ready && app.switcher.a.x < .03f) app.switcher.drop();
        std::vector<Bar*> draw;
        for (auto& b : app.bars) {
            if (b->away) continue;
            bool more = b->step(dt);
            moving |= more;
            if (more || all || b->dirty) draw.push_back(b.get());
        }
        app.preview.draw(app.gfx, app.paint);
        for (Panel* p : app.panels()) if (p->dirty || all) p->draw();
        // One window waits for the screen, whatever its refresh rate. Waiting for several would add up.
        if (draw.empty() && moving && !app.bars.empty() && !app.bars[0]->away) draw.push_back(app.bars[0].get());
        for (size_t i = 0; i < draw.size(); i++) draw[i]->draw(i + 1 == draw.size());
        if (draw.empty() && moving) DwmFlush();
    }
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int) {
    app.inst = inst;
    int n = 0, r;
    PWSTR* arg = CommandLineToArgvW(GetCommandLineW(), &n);
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1;
    if (n > 2 && !lstrcmpW(arg[1], L"--watch")) watch((DWORD)_wtoi(arg[2])), r = 0;
    else if (n > 1 && !lstrcmpW(arg[1], L"--restore")) restoreTaskbar(), r = 0;
    else if (n > 1 && !lstrcmpW(arg[1], L"--check")) r = SUCCEEDED(app.paint.init()) ? 5757 : 1;
    else if (n > 2 && !lstrcmpW(arg[1], L"--shot")) r = shot(arg[2]);
    else if (n > 2 && !lstrcmpW(arg[1], L"--icons")) r = iconTest(arg[2]);
    else if (n > 2 && !lstrcmpW(arg[1], L"--probe")) r = probe(arg[2]);
    else r = run();
    // The process ends here; Windows cleans up faster and more safely than we could.
    ExitProcess(r);
}
