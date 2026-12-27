// The look of the bar. Knows nothing about windows, so it can also draw into a picture.
#pragma once
#include "apps.h"
#include <dwrite.h>

const float BAR_H = 56, PAD = 8, CELL = 48, ICON = 30, CLOCK_W = 86;

struct Scene {
    std::vector<App> apps;
    Spring start{1, 420, 26}, startPress{0, 700, 34};
    Spring quick{1, 420, 26}, quickPress{0, 700, 34};
    Spring width{0, 300, 30};
    Spring tileX{0, 520, 40}, tileA{0, 300, 30}; // the soft light behind what is pointed at
    Spring glow{0, 160, 24};                     // the reflection that follows the pointer
    float mouseX = -1;
    bool inside = false;
    int pressed = -1000;
    HWND front = nullptr;
    std::wstring drag;                      // the app being dragged along the bar
    Spring volume{0, 420, 36}, volumeA{0, 300, 30};
    bool muted = false;

    enum { NONE = -1000, START = -1, QUICK = -2, CLOCK = -3 };
    float startX() const { return PAD + CELL / 2; }
    float quickX() const { return width.x - PAD - CLOCK_W - CELL / 2; }
    float clockX() const { return width.x - PAD - CLOCK_W / 2; }
    int hit(float x) const;
    void aim();          // where everything wants to be
    void step(float dt); // and one step towards it
    bool still() const;
};

struct Painter {
    Com<IDWriteFactory> write;
    Com<IDWriteTextFormat> time, date, letter, label, title;
    HRESULT init();
    void pane(ID2D1RenderTarget* rt, float w, float h); // a sheet of glass: light from above, bright rim
    void draw(ID2D1RenderTarget* rt, Scene& s, const SYSTEMTIME& now);
};
