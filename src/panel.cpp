#include "app.h"
#include <algorithm>
#include <d2d1helper.h>
#include <shellscalingapi.h>

static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_NCCREATE) SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams));
    auto* p = reinterpret_cast<Panel*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    return p && p->hwnd ? p->message(m, w, l) : DefWindowProcW(h, m, w, l);
}
bool Panel::create(const wchar_t* title) {
    WNDCLASSEXW c{};
    c.cbSize = sizeof c;
    c.lpfnWndProc = proc;
    c.hInstance = app.inst;
    c.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    c.lpszClassName = L"WinGlassPanel";
    RegisterClassExW(&c);
    hwnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOREDIRECTIONBITMAP, c.lpszClassName, title, WS_POPUP, 0, 0, 10, 10, nullptr, nullptr, app.inst, this);
    return hwnd != nullptr;
}
void Panel::open(float size) {
    POINT p;
    GetCursorPos(&p);
    MONITORINFO m{};
    m.cbSize = sizeof m;
    GetMonitorInfoW(MonitorFromPoint(p, MONITOR_DEFAULTTOPRIMARY), &m);
    UINT dpi = 96, dpiY;
    GetDpiForMonitor(MonitorFromPoint(p, MONITOR_DEFAULTTOPRIMARY), MDT_EFFECTIVE_DPI, &dpi, &dpiY);
    float sw = (float)(m.rcWork.right - m.rcWork.left), sh = (float)(m.rcWork.bottom - m.rcWork.top);
    scale = std::min({dpi / 96.f * size, sw * .96f / W, sh * .96f / H}); // it has to fit
    middle_ = {(m.rcWork.left + m.rcWork.right) / 2, (m.rcWork.top + m.rcWork.bottom) / 2};
    int w = (int)std::ceil(W * scale), h = (int)std::ceil(H * scale);
    if (surface.w != w || surface.h != h || !surface.target) app.gfx.make(surface, hwnd, w, h);
    HWND f = GetForegroundWindow();
    DWORD pid = 0;
    GetWindowThreadProcessId(f, &pid);
    before_ = pid != GetCurrentProcessId() ? f : nullptr;
    want = dirty = true;
    down = false;
    mx = my = -1;
    a.k = 520, a.c = 45;
    a.to = 1;
    last = {};
    step(0);
    // Allowed, because the key or the click that led here was meant for us.
    SetForegroundWindow(hwnd);
    SetFocus(hwnd);
}
void Panel::close(bool back) {
    if (!want) return;
    want = false;
    shut = GetTickCount64();
    a.to = 0;
    a.k = 1300, a.c = 72; // out of the way at once
    dirty = true;
    if (back && before_ && IsWindow(before_) && !IsIconic(before_)) SetForegroundWindow(before_);
}
bool Panel::step(float dt) {
    if (!want && a.x < .04f) {
        a.jump(0);
        if (IsWindowVisible(hwnd)) ShowWindow(hwnd, SW_HIDE);
        dirty = false; // nobody sees it; a flag left standing would keep the loop running
        return false;
    }
    a.step(dt);
    bool more = moving(dt) || !a.rest();
    // It grows out of its middle, a little.
    float z = .93f + .07f * std::clamp(a.x, 0.f, 1.f);
    int w = (int)std::lround(W * scale * z), h = (int)std::lround(H * scale * z);
    RECT r{middle_.x - w / 2, middle_.y - h / 2, middle_.x - w / 2 + w, middle_.y - h / 2 + h};
    if (!EqualRect(&r, &last) || !IsWindowVisible(hwnd)) {
        last = r;
        SetWindowPos(hwnd, HWND_TOPMOST, r.left, r.top, w, h, SWP_NOACTIVATE | SWP_NOCOPYBITS | SWP_SHOWWINDOW);
    }
    dirty = dirty || more;
    return more;
}
void Panel::draw(bool wait) {
    bool draw = dirty && surface.target;
    dirty = false;
    if (!draw) return;
    float k = std::clamp(a.x, 0.f, 1.f);
    app.gfx.begin(surface, (last.right - last.left) / W);
    auto* dc = app.gfx.dc.p;
    app.paint.pane(dc, W, H);
    Com<ID2D1SolidColorBrush> b;
    if (SUCCEEDED(dc->CreateSolidColorBrush(D2D1::ColorF(1.f, 1.f, 1.f, 1.f), b.put()))) paint(dc, b.p, k);
    if (FAILED(app.gfx.end(surface, wait))) app.lost = true;
}
LRESULT Panel::message(UINT m, WPARAM w, LPARAM l) {
    auto at = [&] { mx = GET_X_LPARAM(l) / scale, my = GET_Y_LPARAM(l) / scale, dirty = true; };
    switch (m) {
    case WM_NCCALCSIZE: return 0;
    case WM_NCACTIVATE: return DefWindowProcW(hwnd, m, TRUE, -1); // the material fades on inactive windows
    case WM_ERASEBKGND: return 1;
    case WM_ACTIVATE:
        if (LOWORD(w) == WA_INACTIVE) close();
        return 0;
    case WM_MOUSEMOVE: {
        TRACKMOUSEEVENT t{sizeof t, TME_LEAVE, hwnd, 0};
        TrackMouseEvent(&t);
        at();
        if (down) drag();
        moved();
        return 0;
    }
    case WM_MOUSELEAVE: mx = my = -1; dirty = true; return 0;
    case WM_LBUTTONDOWN: at(); down = true; SetCapture(hwnd); press(); return 0;
    case WM_LBUTTONUP: {
        at();
        bool was = down;
        down = false;
        ReleaseCapture();
        if (was) release();
        return 0;
    }
    case WM_RBUTTONUP: at(); other(); return 0;
    case WM_MOUSEWHEEL: wheel((float)GET_WHEEL_DELTA_WPARAM(w) / WHEEL_DELTA); dirty = true; return 0;
    case WM_KEYDOWN: key(w); dirty = true; return 0;
    case WM_CHAR: type((wchar_t)w); dirty = true; return 0;
    // Alt is often still held from the shortcut. It must not open a menu, and typing goes on regardless.
    case WM_SYSKEYDOWN:
        if (w == VK_F4) close(true);
        else if (w != VK_MENU && w != VK_SPACE) key(w);
        dirty = true;
        return 0;
    case WM_SYSKEYUP: return 0;
    case WM_SYSCHAR:
        if (w > 32) type((wchar_t)w), dirty = true;
        return 0;
    case WM_SYSCOMMAND:
        if ((w & 0xFFF0) == SC_KEYMENU) return 0;
        break;
    case WM_CLOSE: close(true); return 0;
    }
    return DefWindowProcW(hwnd, m, w, l);
}
