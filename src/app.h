// What all parts share.
#pragma once
#include "apps.h"
#include "gfx.h"
#include "paint.h"
#include "wallpaper.h"
#include <memory>

struct Settings {
    int shortcut = 0;       // which of the shortcuts below
    int glass = 0;
    float size = 1, tint = .4f;
    bool wallpaper = true;  // colours from the wallpaper
    bool files = true;      // also find files
    bool switchTo = true;   // go to an app that is open already, instead of starting it twice
    void load();
    void save() const;
};
struct Shortcut { const wchar_t* name; UINT mods, key; };
extern const Shortcut SHORTCUTS[3];

// A glass window in the middle of the screen. It closes when something else is clicked.
struct Panel {
    HWND hwnd = nullptr;
    Surface surface;
    float W = 0, H = 0, scale = 1;
    Spring a{0, 520, 45};
    bool want = false, dirty = false, down = false;
    float mx = -1, my = -1;
    RECT last{};
    ULONGLONG shut = 0; // when it was closed
    virtual ~Panel() = default;
    bool create(const wchar_t* title);
    void open(float size); // on the screen the pointer is on; set W and H first
    void close(bool back = false); // back: to the window that was in front before
    bool step(float dt);
    void draw(bool wait);
    LRESULT message(UINT m, WPARAM w, LPARAM l);
protected:
    HWND before_ = nullptr;
    POINT middle_{};
    virtual bool moving(float) { return false; }
    virtual void paint(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* b, float k) = 0;
    virtual void press() {}
    virtual void drag() {}
    virtual void release() {}
    virtual void moved() {}
    virtual void other() {} // the right button
    virtual void wheel(float) {}
    virtual void key(WPARAM) {}
    virtual void type(wchar_t) {}
    static bool in(const D2D1_RECT_F& r, float x, float y) { return x >= r.left && x < r.right && y >= r.top && y < r.bottom; }
};

struct Item {
    std::wstring name, id, key, launch;
    Com<IWICBitmap> icon;
    Com<ID2D1Bitmap> bitmap;
    int used = 0, kind = 0; // -1: a file
    bool open = false;
};
using Items = std::vector<std::shared_ptr<Item>>;
struct Launcher : Panel {
    struct Part { const wchar_t* title; int first, count, row; float y; }; // one under the other, each from a new row
    std::vector<Part> parts;
    Items all, shown, fileItems;
    std::vector<Open> windows; // as they were when it opened
    std::wstring query;
    int kind = 0, selected = 0, pressed = -1;
    Spring scroll{0, 260, 32}, selX{0, 520, 42}, selY{0, 520, 42};
    ULONGLONG scanned = 0;
    void toggle();
    void scan(); // looks for programs, on a thread of its own
    void take(); // what that thread has found so far
    void filter();
protected:
    void run(int i, bool anew);
    const Open* openOne(const Item& i) const;
    int at(float x, float y) const;
    D2D1_RECT_F cell(int i) const;
    D2D1_RECT_F chip(int i) const;
    D2D1_RECT_F gear() const;
    void where(int i, int& row, int& col) const;
    int index(int row, int col) const;
    float rowY(int row) const;
    float most() const;
    void show(int i);
    bool moving(float dt) override;
    void paint(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* b, float k) override;
    void press() override;
    void release() override;
    void other() override;
    void wheel(float n) override;
    void key(WPARAM k) override;
    void type(wchar_t c) override;
};
struct SettingsPanel : Panel {
    int active = -1;
    std::vector<Spring> knobs;
    void toggle();
protected:
    bool moving(float dt) override;
    void paint(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* b, float k) override;
    void press() override;
    void drag() override;
    void release() override;
    void key(WPARAM k) override { if (k == VK_ESCAPE) close(true); }
};

struct Shared {
    HINSTANCE inst = nullptr;
    HWND host = nullptr; // never seen; holds the shortcut and the tray icon
    Settings set;
    Gfx gfx;
    Painter paint;
    Com<IWICImagingFactory> wic;
    Palette palette;
    Launcher launcher;
    SettingsPanel settings;
    bool taken = false; // another program has the shortcut
    bool lost = false;  // the graphics driver was reset
    void style();       // glass and colours of both windows
    void listen();      // for the shortcut
    HRESULT graphics();
};
extern Shared app;

const UINT WM_FOUND = WM_APP + 1, WM_TRAY = WM_APP + 2;
bool autostart();
void setAutostart(bool on);
