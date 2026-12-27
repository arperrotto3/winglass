// Alt+Tab: live pictures of all windows on cards of glass, the one used last first.
#include "app.h"
#include <algorithm>
using namespace D2D1;

// A card: the picture with a small margin, and below it the icon with the title.
static const float GAP = 16, EDGE = 26, PADC = 9, FOOT = 38, NAME = 54;

void Switcher::command(int what) {
    if (what == DONE) {
        KillTimer(app.host, SWITCH);
        HWND to = selected >= 0 && selected < (int)tiles.size() ? tiles[selected].window : nullptr;
        bool was = ready;
        ready = false;
        leave();
        if (was && to) bring(to);
        return;
    }
    if (what == CANCEL) {
        KillTimer(app.host, SWITCH);
        ready = false;
        return leave();
    }
    if (!ready) {
        // Only after a moment: a quick Alt+Tab changes the window and shows nothing.
        fill();
        ready = true;
        selected = 0;
        SetTimer(app.host, SWITCH, 110, nullptr);
    }
    int n = (int)tiles.size();
    if (!n) return;
    if (what == NEXT) selected = (selected + 1) % n;
    if (what == BACK) selected = (selected + n - 1) % n;
    if (what == UP && selected >= cols) selected -= cols;
    if (what == DOWN) selected = std::min(selected + cols, n - 1);
    dirty = true;
}
void Switcher::leave() {
    a.k = 1100, a.c = 62; // out of the way at once
    close();
}
void Switcher::drop() {
    for (auto& t : tiles) if (t.thumb) DwmUnregisterThumbnail(t.thumb);
    tiles.clear();
    if (shade && IsWindowVisible(shade)) ShowWindow(shade, SW_HIDE);
}
void Switcher::fill() {
    drop();
    for (auto& o : openWindows()) {
        Tile t;
        t.window = o.window;
        wchar_t b[200] = L"";
        GetWindowTextW(o.window, b, 200);
        t.title = b;
        t.name = o.name;
        t.launch = o.launch;
        // The name a person would use: that of the pin, if there is one.
        for (auto& p : pins) if (p.key == o.key || (!o.id.empty() && p.id == o.id)) t.name = p.name;
        if (!t.name.empty()) CharUpperBuffW(&t.name[0], 1);
        iconOf(t.launch, L"", t.icon);
        tiles.push_back(std::move(t));
    }
}
void Switcher::icons() {
    for (auto& t : tiles) if (!t.icon && iconOf(t.launch, L"", t.icon) == IconState::There) dirty = true;
}
void Switcher::appear() {
    if (!ready || tiles.empty() || app.bars.empty()) return;
    app.closePanels(this);
    app.preview.hide();
    HMONITOR m = MonitorFromWindow(GetForegroundWindow(), MONITOR_DEFAULTTOPRIMARY);
    Bar* on = app.bars[0].get();
    for (auto& b : app.bars) if (b->monitor == m) on = b.get();
    float w = (on->area.right - on->area.left) / on->scale * .86f, h = (on->area.bottom - on->area.top) / on->scale * .76f;
    int n = (int)tiles.size();
    auto measure = [&] {
        W = EDGE * 2 + cols * (tw + GAP) - GAP;
        H = EDGE * 2 + (n + cols - 1) / cols * (th + GAP) - GAP + NAME;
    };
    // As large as they fit. `tw` and `th` are those of the whole card.
    for (tw = 330;; tw -= 20) {
        th = (tw - PADC * 2) * 9 / 16 + PADC + FOOT;
        cols = std::clamp((int)((w - EDGE * 2 + GAP) / (tw + GAP)), 1, n);
        measure();
        if (H <= h || tw <= 130) break;
    }
    // Two even rows look better than one full one and a straggler.
    if (n > cols && n % cols && n <= cols * 2) cols = (n + 1) / 2, measure();
    W = std::max(W, 420.f);
    GetCursorPos(&rested);
    auto c = card(selected);
    selX.jump(c.left), selY.jump(c.top);
    for (size_t i = 0; i < tiles.size(); i++) tiles[i].rise.jump(0), tiles[i].grow.jump((int)i == selected);
    a.k = 380, a.c = 34;
    age = 0;
    // The rest of the screen steps back a little.
    if (!shade) {
        WNDCLASSEXW k{};
        k.cbSize = sizeof k;
        k.lpfnWndProc = DefWindowProcW;
        k.hInstance = app.inst;
        k.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
        k.lpszClassName = L"WinGlassShade";
        RegisterClassExW(&k);
        shade = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_LAYERED | WS_EX_TRANSPARENT, k.lpszClassName, L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, app.inst, nullptr);
    }
    SetLayeredWindowAttributes(shade, 0, 0, LWA_ALPHA);
    SetWindowPos(shade, HWND_TOPMOST, on->area.left, on->area.top, on->area.right - on->area.left, on->area.bottom - on->area.top, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    open(*on, (on->area.right - on->area.left) / on->scale / 2);
    middle_ = (on->area.top + on->area.bottom) / 2;
    SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    for (auto& t : tiles) if (FAILED(DwmRegisterThumbnail(hwnd, t.window, &t.thumb))) t.thumb = nullptr;
}
D2D1_RECT_F Switcher::card(int i) const {
    int n = (int)tiles.size(), row = i / cols, in_ = std::min(cols, n - row * cols);
    // A row that is not full stands in the middle.
    float x = (W - (in_ * (tw + GAP) - GAP)) / 2 + i % cols * (tw + GAP), y = EDGE + row * (th + GAP);
    return RectF(x, y, x + tw, y + th);
}
// The place of a card right now: one after the other they rise into place, and the chosen one is larger.
D2D1_RECT_F Switcher::now(int i) const {
    auto r = card(i);
    auto& t = tiles[i];
    float g = 6 * std::clamp(t.grow.x, 0.f, 1.2f), y = (1 - t.rise.x) * 22;
    return RectF(r.left - g, r.top - g * .75f + y, r.right + g, r.bottom + g * .75f + y);
}
bool Switcher::moving(float dt) {
    if (tiles.empty() || !cols) return false;
    float k = std::clamp(a.x, 0.f, 1.f);
    if (shade) SetLayeredWindowAttributes(shade, 0, (BYTE)(90 * k), LWA_ALPHA);
    auto c = card(selected);
    selX.to = c.left, selY.to = c.top;
    selX.step(dt), selY.step(dt);
    age += dt;
    bool more = !selX.rest() || !selY.rest();
    for (size_t i = 0; i < tiles.size(); i++) {
        auto& t = tiles[i];
        t.rise.to = age > std::min(.16f, i * .022f);
        t.grow.to = (int)i == selected;
        t.rise.step(dt), t.grow.step(dt);
        more |= !t.rise.rest() || !t.grow.rest() || t.rise.to == 0;
        SIZE s{};
        if (!t.thumb || FAILED(DwmQueryThumbnailSourceSize(t.thumb, &s)) || s.cx <= 0 || s.cy <= 0) continue;
        auto r = now((int)i);
        float w = r.right - r.left - PADC * 2, h = r.bottom - r.top - PADC - FOOT, f = std::min(w / s.cx, h / s.cy);
        float cx = (r.left + r.right) / 2, cy = r.top + PADC + h / 2 - (1 - k) * 18;
        DWM_THUMBNAIL_PROPERTIES p{};
        p.dwFlags = DWM_TNP_RECTDESTINATION | DWM_TNP_VISIBLE | DWM_TNP_OPACITY;
        p.rcDestination = {(int)((cx - s.cx * f / 2) * scale), (int)((cy - s.cy * f / 2) * scale), (int)((cx + s.cx * f / 2) * scale), (int)((cy + s.cy * f / 2) * scale)};
        p.fVisible = !IsIconic(t.window);
        p.opacity = (BYTE)(255 * k * std::clamp(t.rise.x, 0.f, 1.f));
        DwmUpdateThumbnailProperties(t.thumb, &p);
    }
    return more;
}
void Switcher::paint(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* b, float k) {
    auto& p = app.paint;
    float o = k;
    auto white = [&](float v) { b->SetColor(ColorF(1.f, 1.f, 1.f, v * o)); return b; };
    auto accent = [&](float v) { b->SetColor(ColorF(p.r.x, p.g.x, p.b.x, v * o)); return b; };
    // Light behind the chosen card, in the colour of the wallpaper, softer and softer outwards.
    for (int i = 9; i > 0; i--) {
        float g = 5 + i * 2.2f;
        dc->FillRoundedRectangle(RoundedRect(RectF(selX.x - g, selY.x - g, selX.x + tw + g, selY.x + th + g), 13 + g, 13 + g), accent(.028f));
    }
    for (size_t i = 0; i < tiles.size(); i++) {
        auto& t = tiles[i];
        auto r = now((int)i);
        float g = std::clamp(t.grow.x, 0.f, 1.f);
        o = k * std::clamp(t.rise.x, 0.f, 1.f);
        auto c = RoundedRect(r, 13, 13);
        b->SetColor(ColorF(.04f, .045f, .07f, .42f * o));
        dc->FillRoundedRectangle(c, b);
        // The card itself: glass with light from above.
        Com<ID2D1GradientStopCollection> s;
        Com<ID2D1LinearGradientBrush> l;
        D2D1_GRADIENT_STOP st[] = {{0, ColorF(1.f, 1.f, 1.f, (.15f + .13f * g) * o)}, {.5f, ColorF(1.f, 1.f, 1.f, (.05f + .06f * g) * o)}, {1, ColorF(1.f, 1.f, 1.f, (.08f + .09f * g) * o)}};
        if (SUCCEEDED(dc->CreateGradientStopCollection(st, 3, s.put())) && SUCCEEDED(dc->CreateLinearGradientBrush(LinearGradientBrushProperties({0, r.top}, {0, r.bottom}), s.p, l.put()))) dc->FillRoundedRectangle(c, l.p);
        dc->DrawRoundedRectangle(c, white(.16f * (1 - g)), 1);
        if (g > .01f) dc->DrawRoundedRectangle(c, accent(g), 2);

        float ph = r.bottom - r.top - PADC - FOOT, fy = r.bottom - FOOT / 2;
        if (!t.bitmap && t.icon) dc->CreateBitmapFromWicBitmap(t.icon.p, nullptr, t.bitmap.put());
        if (t.bitmap) dc->DrawBitmap(t.bitmap.p, RectF(r.left + PADC + 2, fy - 11, r.left + PADC + 24, fy + 11), o, D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC);
        dc->DrawText(t.title.c_str(), (UINT32)t.title.size(), p.title.p, RectF(r.left + PADC + 33, r.bottom - FOOT, r.right - PADC, r.bottom), white(.78f + .22f * g), D2D1_DRAW_TEXT_OPTIONS_CLIP);
        if (!t.thumb || IsIconic(t.window)) {
            // A minimized window has no picture.
            float cx = (r.left + r.right) / 2, cy = r.top + PADC + ph / 2, z = std::min(34.f, ph * .3f);
            dc->FillRoundedRectangle(RoundedRect(RectF(r.left + PADC, r.top + PADC, r.right - PADC, r.top + PADC + ph), 8, 8), white(.05f));
            if (t.bitmap) dc->DrawBitmap(t.bitmap.p, RectF(cx - z, cy - z, cx + z, cy + z), o, D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC);
        }
    }
    // Which program it is, large, in the middle below.
    o = k;
    if (selected < (int)tiles.size()) {
        auto& t = tiles[selected];
        Com<IDWriteTextLayout> l;
        if (SUCCEEDED(p.write->CreateTextLayout(t.name.c_str(), (UINT32)t.name.size(), p.head.p, W - EDGE * 2, 30, l.put()))) {
            l->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            dc->DrawTextLayout({EDGE, H - EDGE - 24}, l.p, white(.97f));
        }
    }
}
int Switcher::at(float x, float y) const {
    for (int i = 0; cols && i < (int)tiles.size(); i++) if (in(card(i), x, y)) return i;
    return -1;
}
void Switcher::moved() {
    // The pointer only counts once it has moved: it may happen to rest where the panel appears.
    POINT p;
    GetCursorPos(&p);
    if (p.x == rested.x && p.y == rested.y) return;
    int i = at(mx, my);
    if (i >= 0) selected = i;
}
void Switcher::release() {
    int i = at(mx, my);
    if (i < 0) return;
    selected = i;
    stopSwitching();
    command(DONE);
}
