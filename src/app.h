// What all parts share.
#pragma once
#include "gfx.h"
#include "paint.h"
#include "preview.h"
#include "tray.h"
#include "wallpaper.h"
#include <memory>

struct Settings {
    bool replace = false;   // hide the Windows taskbar
    bool allScreens = true;
    bool wallpaper = true;  // colours from the wallpaper
    bool stats = true, claude = true;
    bool appsButton = true, tray = true;
    bool ownStart = true;   // our Start menu instead of the one of Windows
    bool winKey = false;    // and also for the Windows key
    int glass = 0;
    float size = 1, tint = .4f, bounce = .4f, magnify = .32f;
    void load();
    void save() const;
};

struct Bar {
    HWND hwnd = nullptr;
    HMONITOR monitor = nullptr;
    RECT area{};
    bool primary = false;
    Scene scene;
    Surface surface;
    float scale = 1;
    bool away = false;   // a full-screen program covers this screen
    bool docked = false; // Windows keeps other windows off our strip
    bool dirty = true;
    std::wstring hoverKey; // what the pointer rests on
    float downX = 0;
    RECT last{};

    ~Bar();
    bool create(HMONITOR m);
    int px(float v) const { return (int)std::lround(v * scale); }
    int iconPx() const { return px(ICON * 1.4f); }
    bool step(float dt); // true while something moves
    void draw(bool wait);
    void place();
    void dock(bool on);
    void refresh(const std::vector<Open>& open);
    void setAway(bool on);
    App* find(const std::wstring& key);
    void hovering();
    void openPreview();
    void drop(bool keep);
    void click(int what);
    bool trayClick(int what, TrayClick how);
    void menu(int what);
    float centreOf(float x) const { return (last.left - area.left) / scale + x; }
    LRESULT message(UINT m, WPARAM w, LPARAM l);
};

// A glass window that comes out of the bar and closes when something else is clicked.
struct Panel {
    HWND hwnd = nullptr;
    Surface surface;
    float W = 0, H = 0, scale = 1;
    bool centred = false; // in the middle of the screen instead of above the bar
    Spring a{0, 420, 36};
    bool want = false, dirty = false, down = false;
    float mx = -1, my = -1;
    RECT last{};
    virtual ~Panel() = default;
    bool create(const wchar_t* title);
    void open(Bar& from, float centre); // set W and H first
    void close() { want = false; a.to = 0; dirty = true; }
    bool step(float dt);
    void draw();
    LRESULT message(UINT m, WPARAM w, LPARAM l);
protected:
    int bottom_ = 0, left_ = 0, middle_ = 0;
    virtual bool moving(float) { return false; }
    virtual void paint(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* b, float k) = 0;
    virtual void press() {}
    virtual void drag() {}
    virtual void release() {}
    virtual void other() {} // the right button
    virtual void middle() {}
    virtual void wheel(float) {}
    virtual void key(WPARAM) {}
    virtual void type(wchar_t) {}
    static bool in(const D2D1_RECT_F& r, float x, float y) { return x >= r.left && x < r.right && y >= r.top && y < r.bottom; }
};

struct StartItem {
    std::wstring name, id, key, launch;
    Com<IWICBitmap> icon;
    Com<ID2D1Bitmap> bitmap;
    int used = 0, kind = 0;
};
// Two of them: the menu above the Start button, and the large one with all apps in the middle of the screen.
struct StartMenu : Panel {
    bool big;
    int cols;
    float cw, ch, top, foot, half;
    int kind = 0, sug = 0; // the chosen group, and how many suggestions come first
    explicit StartMenu(bool large);
    std::vector<std::shared_ptr<StartItem>> all, shown;
    std::wstring query;
    int selected = 0, pressed = -1;
    Spring scroll{0, 260, 32}, selX{0, 520, 42}, selY{0, 520, 42};
    ULONGLONG scanned = 0;
    int sure = -1; // the power button that was pressed once
    void toggle(Bar& from);
    void scan(); // looks for programs, on a thread of its own
    void take(); // what that thread has found so far
    void filter();
    void run(int i);
    int at(float x, float y) const;
    D2D1_RECT_F power(int i) const;
    D2D1_RECT_F cell(int i) const;
    D2D1_RECT_F chip(int i) const;
    void where(int i, int& row, int& col) const;
    int index(int row, int col) const;
    float rowY(int row) const;
    float most() const;
    void show(int i);
protected:
    bool moving(float dt) override;
    void paint(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* b, float k) override;
    void press() override;
    void release() override;
    void other() override;
    void wheel(float n) override;
    void key(WPARAM k) override;
    void type(wchar_t c) override;
};
struct TrayPanel : Panel {
    std::vector<TrayIcon> icons;
    std::vector<Com<ID2D1Bitmap>> bitmaps;
    int pressed = -1;
    ULONGLONG clicked = 0;
    std::wstring clickedKey;
    void toggle(Bar& from, float centre);
    void update();
    int at(float x, float y) const;
protected:
    void paint(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* b, float k) override;
    void press() override { pressed = at(mx, my); }
    void release() override;
    void other() override;
    void middle() override;
    void key(WPARAM k) override { if (k == VK_ESCAPE) close(); }
};
struct SettingsPanel : Panel {
    int active = -1;
    std::vector<Spring> knobs;
    void toggle(Bar& from, float centre);
protected:
    bool moving(float dt) override;
    void paint(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* b, float k) override;
    void press() override;
    void drag() override;
    void release() override;
    void key(WPARAM k) override { if (k == VK_ESCAPE) close(); }
};

struct Shared {
    HINSTANCE inst = nullptr;
    HWND host = nullptr; // never seen; hears what Windows tells everybody
    Settings set;
    Gfx gfx;
    Painter paint;
    Com<IWICImagingFactory> wic;
    Palette palette;
    std::vector<std::unique_ptr<Bar>> bars;
    Preview preview;
    Bar* over = nullptr; // whose preview it is
    StartMenu start{false}, apps{true};
    TrayPanel tray;
    std::vector<TrayIcon> icons;      // of the notification area, as of now
    std::vector<std::wstring> kept;   // the ones that stay on the bar
    SettingsPanel settings;
    bool dirty = true, rebuild = false;
    void style();             // glass and colours of every window
    void apply();             // after a setting has changed
    void setReplace(bool on);
    void readings();
    void trays();
    void keepTray(const std::wstring& key);
    void closePanels(const Panel* but = nullptr);
    std::vector<Panel*> panels() { return {&start, &apps, &settings, &tray}; }
    void refresh();
    void scroll(int steps);   // the volume
    HRESULT graphics();
    void screens();
};
extern Shared app;

enum { TICK = 1, SETTLE, HOVER, UNHOVER, QUIET, SURE };
const UINT WM_APPBAR = WM_APP + 1, WM_REFRESH = WM_APP + 2, WM_READING = WM_APP + 3, WM_FOUND = WM_APP + 4, WM_WINKEY = WM_APP + 5, WM_TRAY = WM_APP + 6;
bool autostart();
void setAutostart(bool on);
void sendKey(WORD key); // together with the Windows key; 0 for that key alone
void listenForWin(bool on);
