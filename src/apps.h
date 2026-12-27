// Which apps are pinned or open, and how to start, show and close them.
#pragma once
#include "common.h"
#include <d2d1.h>
#include <wincodec.h>

struct Pin { std::wstring key, id, name, launch; };
struct App {
    std::wstring key;    // program path, or the id of a packaged app
    std::wstring id;     // what the app calls itself towards Windows, if it does
    std::wstring name;
    std::wstring launch; // what to hand to the shell to start it
    bool pinned = false;
    bool gone = false;   // on its way out
    std::vector<HWND> windows;
    Com<IWICBitmap> icon;
    Com<ID2D1Bitmap> bitmap; // on the graphics card
    Spring size{0, 260, 24};   // 0 absent, 1 there
    Spring zoom{1, 420, 26};   // grows under the pointer
    Spring press{0, 700, 34};  // sinks when pressed
    Spring hop{0, 260, 13};    // jumps when started
    Spring mark{0, 420, 30};   // the little line below
    Spring slide{0, 420, 32};  // how far it still is from its place
    float x = 0;               // centre, set by the layout
};

// Our own list. The first time it is taken from the Windows taskbar.
extern std::vector<Pin> pins;
void loadPins();
void savePins();
bool isPinned(const std::wstring& key, const std::wstring& id);

Com<IWICBitmap> iconOf(IWICImagingFactory* wic, const std::wstring& what, int px);
void forgetIcons();
Com<IWICBitmap> loadIcon(IWICImagingFactory* wic, const std::wstring& what, int px); // without remembering it; for other threads

// One look at the desktop, highest window first; shared by all bars.
struct Open { HWND window; std::wstring key, id, launch, name; };
std::vector<Open> openWindows();
// Brings the list of a bar up to date. True if anything changed.
bool refreshApps(std::vector<App>& apps, const std::vector<Open>& open, IWICImagingFactory* wic, int iconPx);
void showApp(App& a, HWND front);
void start(const std::wstring& launch);
void closeApp(const App& a);
void bring(HWND w); // to the front
