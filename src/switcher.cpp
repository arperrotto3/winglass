// Alt+Tab: live pictures of all windows, the one used last first.
#include "app.h"
#include <algorithm>
using namespace D2D1;

static const float GAP = 14, HEAD = 30, EDGE = 20;

void Switcher::command(int what) {
    if (what == DONE) {
        KillTimer(app.host, SWITCH);
        HWND to = selected >= 0 && selected < (int)tiles.size() ? tiles[selected].window : nullptr;
        bool was = ready;
        ready = false;
        close();
        if (was && to) bring(to);
        return;
    }
    if (what == CANCEL) {
        KillTimer(app.host, SWITCH);
        ready = false;
        return close();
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
void Switcher::drop() {
    for (auto& t : tiles) if (t.thumb) DwmUnregisterThumbnail(t.thumb);
    tiles.clear();
}
void Switcher::fill() {
    drop();
    for (auto& o : openWindows()) {
        Tile t;
        t.window = o.window;
        wchar_t b[200] = L"";
        GetWindowTextW(o.window, b, 200);
        t.title = b;
        t.icon = iconOf(app.wic.p, o.launch, app.bars.empty() ? 42 : app.bars[0]->iconPx());
        tiles.push_back(t);
    }
}
void Switcher::appear() {
    if (!ready || tiles.empty() || app.bars.empty()) return;
    app.closePanels(this);
    app.preview.hide();
    HMONITOR m = MonitorFromWindow(GetForegroundWindow(), MONITOR_DEFAULTTOPRIMARY);
    Bar* on = app.bars[0].get();
    for (auto& b : app.bars) if (b->monitor == m) on = b.get();
    float w = (on->area.right - on->area.left) / on->scale * .88f, h = (on->area.bottom - on->area.top) / on->scale * .74f;
    int n = (int)tiles.size();
    // As large as they fit.
    for (tw = 270;; tw -= 20) {
        th = tw * 9 / 16;
        cols = std::clamp((int)((w - EDGE * 2 + GAP) / (tw + GAP)), 1, n);
        int rows = (n + cols - 1) / cols;
        W = EDGE * 2 + cols * (tw + GAP) - GAP;
        H = EDGE * 2 + rows * (th + HEAD + GAP) - GAP;
        if (H <= h || tw <= 110) break;
    }
    // A few in two even rows look better than one straggler.
    if (n > cols && n % cols && n <= cols * 2) {
        cols = (n + 1) / 2;
        W = EDGE * 2 + cols * (tw + GAP) - GAP;
    }
    GetCursorPos(&rested);
    int row = selected / cols;
    selX.jump(EDGE + selected % cols * (tw + GAP));
    selY.jump(EDGE + row * (th + HEAD + GAP));
    open(*on, (on->area.right - on->area.left) / on->scale / 2);
    for (auto& t : tiles) if (FAILED(DwmRegisterThumbnail(hwnd, t.window, &t.thumb))) t.thumb = nullptr;
}
bool Switcher::moving(float dt) {
    if (tiles.empty() || !cols) return false;
    selX.to = EDGE + selected % cols * (tw + GAP);
    selY.to = EDGE + selected / cols * (th + HEAD + GAP);
    selX.step(dt), selY.step(dt);
    float k = std::clamp(a.x, 0.f, 1.f);
    for (size_t i = 0; i < tiles.size(); i++) {
        auto& t = tiles[i];
        SIZE s{};
        if (!t.thumb || FAILED(DwmQueryThumbnailSourceSize(t.thumb, &s)) || s.cx <= 0 || s.cy <= 0) continue;
        float f = std::min(tw / s.cx, th / s.cy), cx = EDGE + i % cols * (tw + GAP) + tw / 2, cy = EDGE + i / cols * (th + HEAD + GAP) + HEAD + th / 2 - (1 - k) * 18;
        DWM_THUMBNAIL_PROPERTIES p{};
        p.dwFlags = DWM_TNP_RECTDESTINATION | DWM_TNP_VISIBLE | DWM_TNP_OPACITY;
        p.rcDestination = {(int)((cx - s.cx * f / 2) * scale), (int)((cy - s.cy * f / 2) * scale), (int)((cx + s.cx * f / 2) * scale), (int)((cy + s.cy * f / 2) * scale)};
        p.fVisible = !IsIconic(t.window);
        p.opacity = (BYTE)(255 * k);
        DwmUpdateThumbnailProperties(t.thumb, &p);
    }
    return !selX.rest() || !selY.rest();
}
void Switcher::paint(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* b, float k) {
    auto& p = app.paint;
    auto white = [&](float o) { b->SetColor(ColorF(1.f, 1.f, 1.f, o * k)); return b; };
    auto sel = RoundedRect(RectF(selX.x - 8, selY.x - 5, selX.x + tw + 8, selY.x + HEAD + th + 8), 11, 11);
    dc->FillRoundedRectangle(sel, white(.15f));
    b->SetColor(ColorF(p.r.x, p.g.x, p.b.x, .75f * k));
    dc->DrawRoundedRectangle(sel, b, 1.6f);
    for (size_t i = 0; i < tiles.size(); i++) {
        auto& t = tiles[i];
        float x = EDGE + i % cols * (tw + GAP), y = EDGE + i / cols * (th + HEAD + GAP);
        if (!t.bitmap && t.icon) dc->CreateBitmapFromWicBitmap(t.icon.p, nullptr, t.bitmap.put());
        if (t.bitmap) dc->DrawBitmap(t.bitmap.p, RectF(x, y + 3, x + 18, y + 21), k, D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC);
        dc->DrawText(t.title.c_str(), (UINT32)t.title.size(), p.title.p, RectF(x + 25, y, x + tw, y + HEAD - 5), white((int)i == selected ? 1.f : .8f), D2D1_DRAW_TEXT_OPTIONS_CLIP);
        if (!t.thumb || IsIconic(t.window)) {
            // A minimized window has no picture.
            dc->FillRoundedRectangle(RoundedRect(RectF(x, y + HEAD, x + tw, y + HEAD + th), 7, 7), white(.07f));
            float cx = x + tw / 2, cy = y + HEAD + th / 2;
            if (t.bitmap) dc->DrawBitmap(t.bitmap.p, RectF(cx - 22, cy - 22, cx + 22, cy + 22), k, D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC);
        }
    }
}
int Switcher::at(float x, float y) const {
    if (!cols || x < EDGE || y < EDGE) return -1;
    int c = (int)((x - EDGE) / (tw + GAP)), r = (int)((y - EDGE) / (th + HEAD + GAP)), i = r * cols + c;
    return c < cols && i < (int)tiles.size() ? i : -1;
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
    command(DONE);
}
