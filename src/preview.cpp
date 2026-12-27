#include "preview.h"
#include <algorithm>
#include <d2d1helper.h>
using namespace D2D1;

void Preview::drop() {
    for (auto& t : tiles) if (t.thumb) DwmUnregisterThumbnail(t.thumb);
    tiles.clear();
}
void Preview::show(const App& app, float centre, const RECT& mon, int below, float s, Painter& p) {
    drop();
    bool fresh = !open();
    key = app.key;
    name = app.name;
    icon = app.icon;
    bitmap.reset();
    monitor = mon;
    bottom = below;
    scale = s;
    hover = -1;
    float room = (mon.right - mon.left) / s - 16;
    size_t most = std::max(1, (int)((room - GAP) / (TW + GAP)));
    for (HWND v : app.windows) {
        if (tiles.size() == most) break;
        Tile t{v};
        wchar_t b[200] = L"";
        GetWindowTextW(v, b, 200);
        t.title = b;
        if (FAILED(DwmRegisterThumbnail(hwnd, v, &t.thumb))) t.thumb = nullptr;
        tiles.push_back(t);
    }
    if (tiles.empty()) {
        Com<IDWriteTextLayout> l;
        DWRITE_TEXT_METRICS m{};
        m.width = 60;
        if (SUCCEEDED(p.write->CreateTextLayout(name.c_str(), (UINT32)name.size(), p.label.p, 600, 30, l.put()))) l->GetMetrics(&m);
        w.to = m.width + 26;
        h.to = 32;
    } else {
        w.to = tiles.size() * (TW + GAP) + GAP;
        h.to = GAP + HEAD + TH + GAP;
    }
    x.to = std::clamp(centre, w.to / 2 + 8, std::max(w.to / 2 + 8, room + 8 - w.to / 2));
    // It appears in place, and glides from one icon to the next.
    if (fresh) x.jump(x.to), w.jump(w.to), h.jump(h.to);
    want = true;
    a.to = 1;
    a.k = 420, a.c = 36; // it opens calmly, and is out of the way at once
}
void Preview::step(float dt) {
    for (Spring* s : {&a, &x, &w, &h}) s->step(dt);
    place();
}
void Preview::place() {
    if (!open()) {
        if (IsWindowVisible(hwnd)) ShowWindow(hwnd, SW_HIDE);
        drop();
        last = {};
        return;
    }
    float k = std::clamp(a.x, 0.f, 1.f);
    int pw = std::max(1, (int)std::lround(w.x * scale)), ph = std::max(1, (int)std::lround(h.x * (.6f + .4f * k) * scale));
    int l = monitor.left + (int)std::lround((x.x - w.x / 2) * scale), b = bottom - (int)std::lround(8 * scale);
    RECT r{l, b - ph, l + pw, b};
    if (!EqualRect(&r, &last) || !IsWindowVisible(hwnd)) {
        last = r;
        SetWindowPos(hwnd, HWND_TOPMOST, r.left, r.top, pw, ph, SWP_NOACTIVATE | SWP_NOCOPYBITS | SWP_SHOWWINDOW);
    }
    for (size_t i = 0; i < tiles.size(); i++) {
        if (!tiles[i].thumb) continue;
        SIZE src{};
        DwmQueryThumbnailSourceSize(tiles[i].thumb, &src);
        if (src.cx <= 0 || src.cy <= 0) continue;
        float f = std::min(TW * scale / src.cx, TH * scale / src.cy);
        float cx = (left() + i * (TW + GAP) + TW / 2) * scale, cy = ph - (GAP + TH / 2) * scale;
        DWM_THUMBNAIL_PROPERTIES p{};
        p.dwFlags = DWM_TNP_RECTDESTINATION | DWM_TNP_VISIBLE | DWM_TNP_OPACITY;
        p.rcDestination = {(int)(cx - src.cx * f / 2), (int)(cy - src.cy * f / 2), (int)(cx + src.cx * f / 2), (int)(cy + src.cy * f / 2)};
        p.fVisible = !IsIconic(tiles[i].window);
        p.opacity = (BYTE)(255 * k);
        DwmUpdateThumbnailProperties(tiles[i].thumb, &p);
    }
}
int Preview::hit(int px, int py, bool* close) const {
    float mx = px / scale - left();
    int i = (int)std::floor(mx / (TW + GAP));
    float in = mx - i * (TW + GAP);
    if (close) *close = false;
    if (i < 0 || i >= (int)tiles.size() || in > TW) return -1;
    if (close) *close = in > TW - 24 && py / scale < GAP + HEAD;
    return i;
}
void Preview::draw(Gfx& g, Painter& p) {
    if (!open() || !surface.target) return;
    g.begin(surface, scale);
    auto* dc = g.dc.p;
    float W = (last.right - last.left) / scale, H = (last.bottom - last.top) / scale, k = std::clamp(a.x, 0.f, 1.f);
    p.pane(dc, W, H);
    Com<ID2D1SolidColorBrush> b;
    if (SUCCEEDED(dc->CreateSolidColorBrush(ColorF(1.f, 1.f, 1.f, 1.f), b.put()))) {
        auto white = [&](float o) { b->SetColor(ColorF(1.f, 1.f, 1.f, o * k)); return b.p; };
        if (tiles.empty()) dc->DrawText(name.c_str(), (UINT32)name.size(), p.label.p, RectF(0, 0, W, H), white(1));
        if (!bitmap && icon) dc->CreateBitmapFromWicBitmap(icon.p, nullptr, bitmap.put());
        for (size_t i = 0; i < tiles.size(); i++) {
            float l = left() + i * (TW + GAP), top = H - GAP - TH - HEAD;
            bool on = hover == (int)i;
            if (on) dc->FillRoundedRectangle(RoundedRect(RectF(l - 5, top - 5, l + TW + 5, H - 5), 7, 7), white(.14f));
            dc->DrawText(tiles[i].title.c_str(), (UINT32)tiles[i].title.size(), p.title.p, RectF(l + 3, top, l + TW - (on ? 26 : 3), top + HEAD - 3), white(.95f));
            if (on) {
                float cx = l + TW - 11, cy = top + 10;
                dc->DrawLine({cx - 4, cy - 4}, {cx + 4, cy + 4}, white(.9f), 1.4f);
                dc->DrawLine({cx - 4, cy + 4}, {cx + 4, cy - 4}, white(.9f), 1.4f);
            }
            if (IsIconic(tiles[i].window) || !tiles[i].thumb) {
                float cx = l + TW / 2, cy = H - GAP - TH / 2;
                dc->FillRoundedRectangle(RoundedRect(RectF(l, H - GAP - TH, l + TW, H - GAP), 6, 6), white(.07f));
                if (bitmap) dc->DrawBitmap(bitmap.p, RectF(cx - 20, cy - 20, cx + 20, cy + 20), k * .9f);
            }
        }
    }
    // The bar waits for the screen; waiting twice would halve the frame rate.
    g.end(surface, false);
}
