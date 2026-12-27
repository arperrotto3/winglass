#include "app.h"
#include <algorithm>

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
    hwnd = CreateWindowExW((passive ? WS_EX_NOACTIVATE : 0) | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOREDIRECTIONBITMAP, c.lpszClassName, title, WS_POPUP, 0, 0, 10, 10, nullptr, nullptr, app.inst, this);
    return hwnd != nullptr;
}
void Panel::open(Bar& from, float centre) {
    scale = from.scale;
    from_ = &from;
    bottom_ = from.last.top - from.px(8);
    H = std::min(H, (bottom_ - from.area.top) / scale - 8);
    middle_ = (from.area.top + bottom_) / 2;
    int w = from.px(W), h = from.px(std::max(H, tall)), room = from.area.right - from.area.left;
    if (surface.w != w || surface.h != h || !surface.target) app.gfx.make(surface, hwnd, w, h);
    left_ = from.area.left + std::clamp(from.px(centre - W / 2), from.px(8), std::max(from.px(8), room - w - from.px(8)));
    want = dirty = true;
    mx = my = -1;
    a.to = 1;
    step(0);
    if (passive) return;
    // Allowed, because the click or the key that led here was ours.
    SetForegroundWindow(hwnd);
    SetFocus(hwnd);
}
bool Panel::step(float dt) {
    if (!want && a.x < .03f) {
        a.jump(0);
        if (IsWindowVisible(hwnd)) ShowWindow(hwnd, SW_HIDE);
        last = {};
        dirty = false; // nobody sees it; a flag left standing would keep the loop running
        return false;
    }
    a.step(dt);
    bool more = moving(dt) || !a.rest();
    float k = std::clamp(a.x, 0.f, 1.f);
    int h = std::max(1, (int)std::lround(H * scale * (.8f + .2f * k)));
    if (from_ && !centred) bottom_ = from_->last.top - from_->px(8);
    int b = centred ? middle_ + h / 2 : bottom_;
    RECT r{left_, b - h, left_ + (int)std::lround(W * scale), b};
    if (!EqualRect(&r, &last) || !IsWindowVisible(hwnd)) {
        last = r;
        SetWindowPos(hwnd, HWND_TOPMOST, r.left, r.top, r.right - r.left, h, SWP_NOACTIVATE | SWP_NOCOPYBITS | SWP_SHOWWINDOW);
    }
    dirty = dirty || more;
    return more;
}
void Panel::draw() {
    if (last.right == last.left || !surface.target) return;
    dirty = false;
    float k = std::clamp(a.x, 0.f, 1.f), h = (last.bottom - last.top) / scale;
    app.gfx.begin(surface, scale);
    auto* dc = app.gfx.dc.p;
    app.paint.pane(dc, W, h);
    // What is inside rises with the window.
    dc->SetTransform(D2D1::Matrix3x2F::Translation(0, (1 - k) * (centred ? -18 : 26)) * D2D1::Matrix3x2F::Scale(scale, scale));
    Com<ID2D1SolidColorBrush> b;
    if (SUCCEEDED(dc->CreateSolidColorBrush(D2D1::ColorF(1.f, 1.f, 1.f, 1.f), b.put()))) paint(dc, b.p, k);
    app.gfx.end(surface, false);
}
LRESULT Panel::message(UINT m, WPARAM w, LPARAM l) {
    auto at = [&] { mx = GET_X_LPARAM(l) / scale, my = GET_Y_LPARAM(l) / scale, dirty = true; };
    switch (m) {
    case WM_NCCALCSIZE: return 0;
    case WM_NCACTIVATE: return DefWindowProcW(hwnd, m, TRUE, -1);
    case WM_ERASEBKGND: return 1;
    case WM_MOUSEACTIVATE: return passive ? MA_NOACTIVATE : MA_ACTIVATE;
    case WM_ACTIVATE:
        if (!passive && LOWORD(w) == WA_INACTIVE && !stays()) close();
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
    case WM_LBUTTONUP:
        at();
        if (down) release();
        down = false;
        ReleaseCapture();
        return 0;
    case WM_RBUTTONUP: at(); other(); return 0;
    case WM_MBUTTONUP: at(); middle(); return 0;
    case WM_MOUSEWHEEL: wheel((float)GET_WHEEL_DELTA_WPARAM(w) / WHEEL_DELTA); dirty = true; return 0;
    case WM_KEYDOWN: key(w); dirty = true; return 0;
    case WM_CHAR: type((wchar_t)w); dirty = true; return 0;
    case WM_CLOSE: close(); return 0;
    }
    return DefWindowProcW(hwnd, m, w, l);
}
