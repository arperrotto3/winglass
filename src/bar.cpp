// One bar on one screen.
#include "app.h"
#include <algorithm>

static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_NCCREATE) SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams));
    auto* b = reinterpret_cast<Bar*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    return b && b->hwnd ? b->message(m, w, l) : DefWindowProcW(h, m, w, l);
}
bool Bar::create(HMONITOR m) {
    WNDCLASSEXW c{};
    c.cbSize = sizeof c;
    c.lpfnWndProc = proc;
    c.hInstance = app.inst;
    c.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    c.lpszClassName = L"WinGlassBar";
    RegisterClassExW(&c);
    MONITORINFO i{};
    i.cbSize = sizeof i;
    GetMonitorInfoW(m, &i);
    monitor = m;
    area = i.rcMonitor;
    primary = i.dwFlags & MONITORINFOF_PRIMARY;
    // Born on its own screen, so it gets the right scale.
    hwnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_NOREDIRECTIONBITMAP, c.lpszClassName, L"WinGlass", WS_POPUP, area.left + 10, area.top + 10, 100, 56,
                           nullptr, nullptr, app.inst, this);
    if (!hwnd) return false;
    dpi = GetDpiForWindow(hwnd) / 96.f;
    scale = dpi * app.size.x;
    // High enough for the largest size, so that changing it needs nothing new.
    return SUCCEEDED(app.gfx.make(surface, hwnd, area.right - area.left, (int)std::ceil(BAR_H * dpi * 1.45f)));
}
Bar::~Bar() {
    dock(false);
    HWND h = hwnd;
    hwnd = nullptr;
    surface.drop();
    if (h) DestroyWindow(h);
}
bool Bar::step(float dt) {
    scale = dpi * app.size.x;
    if (scene.inside) {
        // The bar may have moved under a resting pointer.
        POINT p;
        GetCursorPos(&p);
        ScreenToClient(hwnd, &p);
        scene.mouseX = p.x / scale;
    }
    scene.magnify = app.set.magnify;
    scene.appsButton = app.set.appsButton;
    scene.step(dt);
    place();
    return !scene.still();
}
void Bar::draw(bool wait) {
    dirty = false;
    if (!surface.target) return;
    app.frames++;
    SYSTEMTIME now;
    GetLocalTime(&now);
    app.gfx.begin(surface, scale);
    app.paint.draw(app.gfx.dc.p, scene, now);
    // It fails when the graphics driver was reset.
    if (FAILED(app.gfx.end(surface, wait))) app.rebuild = true;
}
void Bar::place() {
    MONITORINFO m{};
    m.cbSize = sizeof m;
    GetMonitorInfoW(monitor, &m);
    int w = std::min(px(std::max(scene.width.x, 60.f)), (int)(area.right - area.left)), h = px(BAR_H);
    int x = (area.left + area.right - w) / 2;
    int bottom = app.set.replace ? area.bottom : m.rcWork.bottom;
    RECT r{x, bottom - h - px(8), x + w, bottom - px(8)};
    if (EqualRect(&r, &last)) return;
    last = r;
    SetWindowPos(hwnd, HWND_TOPMOST, r.left, r.top, w, h, SWP_NOACTIVATE | SWP_NOCOPYBITS);
}
void Bar::dock(bool on) {
    APPBARDATA d{};
    d.cbSize = sizeof d;
    d.hWnd = hwnd;
    d.uCallbackMessage = WM_APPBAR;
    if (on) {
        if (!docked) SHAppBarMessage(ABM_NEW, &d);
        d.uEdge = ABE_BOTTOM;
        d.rc = area;
        d.rc.top = d.rc.bottom - px(BAR_H + 16);
        SHAppBarMessage(ABM_SETPOS, &d);
    } else if (docked) {
        SHAppBarMessage(ABM_REMOVE, &d);
    }
    docked = on;
}
void Bar::setAway(bool on) {
    if (on == away) return;
    away = on;
    dirty = true;
    if (on && app.over == this) app.preview.hide(), app.preview.a.jump(0), app.preview.step(0);
    ShowWindow(hwnd, on ? SW_HIDE : SW_SHOWNA);
}
App* Bar::find(const std::wstring& key) {
    auto it = std::find_if(scene.apps.begin(), scene.apps.end(), [&](const App& a) { return a.key == key; });
    return it == scene.apps.end() ? nullptr : &*it;
}
void Bar::refresh(const std::vector<Open>& open) {
    HWND f = GetForegroundWindow();
    DWORD pid = 0;
    GetWindowThreadProcessId(f, &pid);
    if (f != scene.front && pid != GetCurrentProcessId()) scene.front = f, dirty = true;
    if (!refreshApps(scene.apps, open)) return;
    dirty = true;
    if (!app.preview.want || app.over != this) return;
    // A window came or went while its picture was showing.
    App* a = find(app.preview.key);
    std::wstring was = hoverKey;
    hoverKey = app.preview.key;
    if (a && !a->gone && (!a->windows.empty() || app.preview.tiles.empty())) openPreview();
    else if (!a || a->gone || a->windows.empty()) app.preview.hide();
    hoverKey = was;
}

// ---- previews

static std::wstring ago(long long then) {
    long long m = (_time64(nullptr) - then) / 60;
    return m < 2 ? L"just now" : m < 120 ? std::to_wstring(m) + L" min ago" : std::to_wstring(m / 60) + L" h ago";
}
void Bar::openPreview() {
    if (!scene.drag.empty()) return;
    for (Panel* p : app.panels()) if (p->want) return;
    app.over = this;
    float x, w;
    if (hoverKey == L"?stats" || hoverKey == L"?claude") {
        bool ai = hoverKey == L"?claude";
        if (!scene.group(ai, x, w)) return;
        Readings r = lastReading();
        App t;
        t.key = hoverKey;
        t.name = ai ? L"Claude plan used \x00B7 updated " + ago(r.seen) : L"Click for Task Manager";
        app.preview.show(t, centreOf(x), area, last.top, scale, app.paint);
    } else if (hoverKey.rfind(L"?tray", 0) == 0 || hoverKey == L"?apps" || hoverKey == L"?update") {
        App t;
        t.key = hoverKey;
        t.name = L"Apps";
        x = scene.gridX();
        if (hoverKey == L"?update") {
            auto u = updateState();
            t.name = u.state == Update::Failed ? u.why : u.state == Update::Ready ? L"WinGlass " + u.version + L" is here. Click to update" : L"Updating\x2026";
            x = scene.updateX();
        }
        for (size_t i = 0; i < scene.tray.size(); i++)
            if (hoverKey == L"?tray" + scene.tray[i].key) {
                x = scene.trayX((int)i);
                for (auto& n : app.icons) if (n.key == scene.tray[i].key) t.name = n.tip;
            }
        for (auto& c : t.name) if (c == L'\n' || c == L'\r') c = L' ';
        if (!t.name.empty()) app.preview.show(t, centreOf(x), area, last.top, scale, app.paint);
    } else if (App* a = find(hoverKey)) {
        if (a->gone) return;
        app.preview.show(*a, centreOf(a->x), area, last.top, scale, app.paint);
    }
    app.dirty = true;
}
void Bar::hovering() {
    int on = scene.drag.empty() && scene.pressed == Scene::NONE ? scene.hit(scene.mouseX) : Scene::NONE;
    std::wstring key = on >= 0 ? scene.apps[on].key : on == Scene::STATS ? L"?stats" : on == Scene::CLAUDE ? L"?claude" : on == Scene::APPS ? L"?apps" : on == Scene::UPDATE ? L"?update" :
                       on <= Scene::TRAY && on != Scene::NONE ? L"?tray" + scene.tray[Scene::TRAY - on].key : L"";
    if (key == hoverKey) return;
    hoverKey = key;
    KillTimer(hwnd, HOVER);
    if (!key.empty()) {
        KillTimer(hwnd, UNHOVER);
        SetTimer(hwnd, HOVER, app.preview.want ? 50 : 380, nullptr);
    } else if (app.preview.want) {
        SetTimer(hwnd, UNHOVER, 220, nullptr);
    }
}

// ---- dragging, clicking, menus

// The end of a drag. The icon glides from the pointer into its new place.
void Bar::drop(bool keep) {
    if (scene.drag.empty()) return;
    scene.drag.clear();
    dirty = true;
    if (!keep) return;
    // The pins remember the order; what is only open for now does not need to. All bars look the same.
    auto rank = [&](const std::wstring& key) { return std::find_if(scene.apps.begin(), scene.apps.end(), [&](const App& a) { return a.key == key; }) - scene.apps.begin(); };
    std::stable_sort(pins.begin(), pins.end(), [&](const Pin& a, const Pin& b) { return rank(a.key) < rank(b.key); });
    savePins();
    for (auto& o : app.bars) {
        if (o.get() == this) continue;
        std::stable_sort(o->scene.apps.begin(), o->scene.apps.end(), [&](const App& a, const App& b) { return rank(a.key) < rank(b.key); });
        o->dirty = true;
    }
}
bool Bar::trayClick(int what, TrayClick how) {
    int i = Scene::TRAY - what;
    if (what == Scene::NONE || i < 0 || i >= (int)scene.tray.size()) return false;
    static ULONGLONG when;
    static std::wstring which;
    auto key = scene.tray[i].key;
    if (how == TrayClick::Left) {
        if (which == key && GetTickCount64() - when < GetDoubleClickTime()) how = TrayClick::Double;
        which = how == TrayClick::Double ? L"" : key;
        when = GetTickCount64();
    }
    for (auto& n : app.icons) if (n.key == key) { clickTray(n, how); break; }
    return true;
}
void Bar::click(int what) {
    if (what == Scene::START) {
        if (app.set.ownStart) app.start.toggle(*this);
        else sendKey(0);
    } else if (what == Scene::APPS) {
        app.apps.toggle(*this);
    } else if (what == Scene::CHEVRON) {
        app.tray.toggle(*this, centreOf(scene.trayX(-1)));
    } else if (trayClick(what, TrayClick::Left)) {
        return;
    } else if (what == Scene::UPDATE) {
        if (updateState().state == Update::Failed) lookForUpdate(app.host, WM_UPDATE);
        else fetchUpdate(app.host, WM_UPDATE);
    } else if (what == Scene::QUICK) {
        if (app.set.ownQuick) app.quick.toggle(*this, centreOf(scene.quickX()));
        else sendKey('A');
    } else if (what == Scene::CLOCK) {
        sendKey('N');
    } else if (what == Scene::STATS) {
        ShellExecuteW(nullptr, L"open", L"taskmgr.exe", nullptr, nullptr, SW_SHOWNORMAL);
    } else if (what >= 0 && what < (int)scene.apps.size()) {
        App& a = scene.apps[what];
        if (a.windows.empty()) a.hop.v = 190;
        HWND front = GetForegroundWindow();
        DWORD pid = 0;
        GetWindowThreadProcessId(front, &pid);
        // The mark follows the click, not the window: that may take a moment.
        scene.front = showApp(a, pid == GetCurrentProcessId() ? scene.front : front);
    }
}
void Bar::menu(int what) {
    enum { NEW = 1, CLOSE, PIN, SETTINGS, REPLACE, QUIT };
    app.preview.hide();
    app.dirty = true;
    KillTimer(hwnd, HOVER);
    bool one = what >= 0 && what < (int)scene.apps.size();
    std::wstring key = one ? scene.apps[what].key : L"";
    HMENU m = CreatePopupMenu();
    if (one) {
        App& a = scene.apps[what];
        AppendMenuW(m, MF_STRING, NEW, (L"Open " + a.name).c_str());
        AppendMenuW(m, MF_STRING, PIN, a.pinned ? L"Unpin from the bar" : L"Pin to the bar");
        if (!a.windows.empty()) AppendMenuW(m, MF_STRING, CLOSE, a.windows.size() > 1 ? L"Close all windows" : L"Close window");
    } else {
        AppendMenuW(m, MF_STRING, SETTINGS, L"Settings");
        AppendMenuW(m, MF_STRING | (app.set.replace ? MF_CHECKED : 0), REPLACE, L"Hide the Windows taskbar");
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(m, MF_STRING, QUIT, L"Quit WinGlass");
    }
    POINT p;
    GetCursorPos(&p);
    float at = scene.mouseX;
    SetForegroundWindow(hwnd); // or the menu would not close when clicking elsewhere
    int r = TrackPopupMenu(m, TPM_RETURNCMD | TPM_BOTTOMALIGN | TPM_CENTERALIGN, p.x, last.top - px(6), 0, hwnd, nullptr);
    DestroyMenu(m);
    dirty = true;
    // The list may have changed while the menu was open.
    App* a = find(key);
    if (r == SETTINGS) app.settings.toggle(*this, centreOf(at));
    else if (r == REPLACE) app.setReplace(!app.set.replace), app.set.save();
    else if (r == QUIT) PostMessageW(app.host, WM_CLOSE, 0, 0);
    else if (r == NEW && a) a->hop.v = 190, ::start(a->launch);
    else if (r == CLOSE && a) closeApp(*a);
    else if (r == PIN && a) {
        if (a->pinned) pins.erase(std::remove_if(pins.begin(), pins.end(), [&](const Pin& q) { return q.key == a->key || (!q.id.empty() && q.id == a->id); }), pins.end());
        else pins.push_back({a->key, a->id, a->name, a->launch});
        savePins();
        app.refresh();
    }
}

LRESULT Bar::message(UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_NCCALCSIZE: return 0;
    case WM_NCACTIVATE: return DefWindowProcW(hwnd, m, TRUE, -1); // the material fades on inactive windows
    case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
    case WM_ERASEBKGND: return 1;
    case WM_MOUSEMOVE: {
        if (!scene.inside) {
            TRACKMOUSEEVENT t{sizeof t, TME_LEAVE, hwnd, 0};
            TrackMouseEvent(&t);
        }
        scene.inside = true;
        scene.mouseX = GET_X_LPARAM(l) / scale;
        if (scene.pressed >= 0 && scene.pressed < (int)scene.apps.size() && w & MK_LBUTTON && std::fabs(scene.mouseX - downX) > 6) {
            scene.drag = scene.apps[scene.pressed].key;
            scene.pressed = Scene::NONE;
        }
        hovering();
        dirty = true;
        return 0;
    }
    case WM_MOUSELEAVE:
        scene.inside = false;
        scene.pressed = Scene::NONE;
        hoverKey.clear();
        KillTimer(hwnd, HOVER);
        if (app.preview.want) SetTimer(hwnd, UNHOVER, 220, nullptr);
        dirty = true;
        return 0;
    case WM_LBUTTONDOWN: {
        downX = GET_X_LPARAM(l) / scale;
        scene.pressed = scene.hit(downX);
        KillTimer(hwnd, HOVER);
        app.preview.hide();
        // The button of an open panel closes it when it is let go.
        app.closePanels(scene.pressed == Scene::START ? (Panel*)&app.start : scene.pressed == Scene::APPS ? (Panel*)&app.apps : scene.pressed == Scene::CHEVRON ? (Panel*)&app.tray : scene.pressed == Scene::QUICK ? (Panel*)&app.quick : nullptr);
        SetCapture(hwnd);
        app.dirty = true;
        return 0;
    }
    case WM_LBUTTONUP: {
        int on = scene.hit(GET_X_LPARAM(l) / scale), was = scene.pressed;
        scene.pressed = Scene::NONE;
        dirty = true;
        bool dragged = !scene.drag.empty();
        drop(true);
        ReleaseCapture();
        if (!dragged && on != Scene::NONE && on == was) click(on);
        return 0;
    }
    case WM_CAPTURECHANGED: drop(false); return 0;
    case WM_MOUSEWHEEL: {
        // Fine wheels and touchpads send parts of a step.
        static int rest;
        rest += GET_WHEEL_DELTA_WPARAM(w);
        if (int n = rest / WHEEL_DELTA) rest -= n * WHEEL_DELTA, app.scroll(n);
        return 0;
    }
    case WM_MBUTTONUP: {
        int on = scene.hit(GET_X_LPARAM(l) / scale);
        if (on <= Scene::TRAY && on != Scene::NONE) app.keepTray(scene.tray[Scene::TRAY - on].key);
        if (on >= 0) scene.apps[on].hop.v = 190, ::start(scene.apps[on].launch), dirty = true;
        return 0;
    }
    case WM_RBUTTONUP:
        app.closePanels();
        if (!trayClick(scene.hit(GET_X_LPARAM(l) / scale), TrayClick::Right)) menu(scene.hit(GET_X_LPARAM(l) / scale));
        return 0;
    case WM_TIMER:
        KillTimer(hwnd, w);
        if (w == HOVER) {
            openPreview();
        } else if (w == UNHOVER) {
            POINT p;
            GetCursorPos(&p);
            if (WindowFromPoint(p) != app.preview.hwnd && std::all_of(app.bars.begin(), app.bars.end(), [](auto& b) { return b->hoverKey.empty(); })) app.preview.hide();
        }
        app.dirty = true;
        return 0;
    case WM_DPICHANGED: app.rebuild = true; return 0;
    }
    return DefWindowProcW(hwnd, m, w, l);
}
