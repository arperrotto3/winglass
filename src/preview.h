// The glass panel above an icon: live pictures of its windows, or just its name.
#pragma once
#include "gfx.h"
#include "paint.h"
#include <dwmapi.h>

struct Preview {
    struct Tile { HWND window; HTHUMBNAIL thumb = nullptr; std::wstring title; };
    HWND hwnd = nullptr;
    Surface surface;
    std::wstring key, name;
    std::vector<Tile> tiles;
    Com<IWICBitmap> icon; // for minimized windows, which have no picture
    Com<ID2D1Bitmap> bitmap;
    bool want = false;
    int hover = -1;
    Spring a{0, 340, 32}, x{0, 380, 34}, w{0, 380, 34}, h{0, 380, 34};
    RECT monitor{}, last{};
    int bottom = 0;
    float scale = 1;

    // `centre` is the icon's, in units from the left of the monitor; `below` the top of the bar in pixels.
    void show(const App& app, float centre, const RECT& mon, int below, float scale, Painter& p);
    void hide() { want = false; a.to = 0; hover = -1; a.k = 1100; a.c = 62; }
    void step(float dt);
    bool still() const { return a.rest() && x.rest() && w.rest() && h.rest(); }
    bool open() const { return want || a.x > .02f; }
    void draw(Gfx& g, Painter& p);
    int hit(int px, int py, bool* close) const; // which window is under this point
    void drop();
private:
    void place();
    float left() const { return w.x / 2 - (float)tiles.size() * (TW + GAP) / 2 + GAP / 2; }
    static constexpr float TW = 208, TH = 117, GAP = 10, HEAD = 24;
};
