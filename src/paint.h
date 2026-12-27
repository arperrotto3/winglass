// The look of the bar. Knows nothing about windows, so it can also draw into a picture.
#pragma once
#include "apps.h"
#include "sense.h"
#include <dwrite.h>

const float BAR_H = 56, PAD = 8, CELL = 48, ICON = 32, CLOCK_W = 86, GAUGE = 42, TRAYW = 30;

struct Gauge {
    std::wstring label, text;
    bool ai = false;
    Spring level{0, 300, 34};
};
struct Kept { std::wstring key; unsigned serial = 0; Com<IWICBitmap> icon; Com<ID2D1Bitmap> bitmap; }; // a tray icon on the bar
struct Scene {
    std::vector<App> apps;
    std::vector<Gauge> gauges; // those of the PC first, then Claude
    std::vector<Kept> tray;
    bool chevron = false, update = false, appsButton = true;
    Spring start{1, 620, 33}, startPress{0, 1500, 62};
    Spring grid{1, 620, 33}, gridPress{0, 1500, 62};
    Spring quick{1, 620, 33}, quickPress{0, 1500, 62};
    Spring startLift{0, 380, 20, true}, gridLift{0, 380, 20, true}, quickLift{0, 380, 20, true};
    Spring width{0, 300, 30};
    Spring tileX{0, 520, 40}, tileW{42, 520, 40}, tileA{0, 300, 30}; // the soft light behind what is pointed at
    Spring glow{0, 160, 24};                // the reflection that follows the pointer
    Spring volume{0, 420, 36}, volumeA{0, 300, 30};
    bool muted = false;
    float mouseX = -1, magnify = .3f;
    bool inside = false;
    int pressed = -1000;
    HWND front = nullptr;
    std::wstring drag; // the app being dragged along the bar

    enum { NONE = -1000, START = -1, QUICK = -2, CLOCK = -3, STATS = -4, CLAUDE = -5, APPS = -6, CHEVRON = -7, UPDATE = -8, TRAY = -100 }; // TRAY - n is the nth tray icon
    float startX() const { return PAD + CELL / 2; }
    float gridX() const { return PAD + CELL * 1.5f; }
    float appsL() const { return PAD + CELL * (appsButton ? 2 : 1) + 8; }
    float trayW() const { return (tray.size() + chevron + update) * TRAYW + (chevron || update || !tray.empty() ? 6 : 0); }
    float trayL() const { return gaugesL() - trayW(); }
    float trayX(int i) const { return trayL() + (i + chevron + update + .5f) * TRAYW; } // -1 is the chevron
    float updateX() const { return trayL() + TRAYW / 2; }
    float quickX() const { return width.x - PAD - CLOCK_W - CELL / 2; }
    float clockX() const { return width.x - PAD - CLOCK_W / 2; }
    float gaugesL() const { return width.x - PAD - CLOCK_W - CELL - gauges.size() * GAUGE - (gauges.empty() ? 0 : 4); }
    // The middle and width of one group of gauges.
    bool group(bool ai, float& x, float& w) const;
    void read(const Readings& r, bool stats, bool claude);
    int hit(float x) const;
    void aim();          // where everything wants to be
    void step(float dt); // and one step towards it
    bool still() const;
};

struct Painter {
    Com<IDWriteFactory> write;
    Com<IDWriteTextFormat> time, date, letter, label, title, tiny, value, head;
    Spring r{1, 60, 16}, g{1, 60, 16}, b{1, 60, 16}; // the accent; it fades when the wallpaper changes
    HRESULT init();
    void pane(ID2D1RenderTarget* rt, float w, float h); // a sheet of glass: light from above, bright rim
    static void picture(ID2D1RenderTarget* rt, ID2D1Bitmap* b, D2D1_RECT_F r, float alpha); // in the best quality there is
    void draw(ID2D1RenderTarget* rt, Scene& s, const SYSTEMTIME& now);
};
