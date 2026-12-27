// Which apps are pinned or open, and how to start, show and close them.
#pragma once
#include "common.h"
#include <d2d1.h>
#include <wincodec.h>

struct App {
    std::wstring key;    // program path, or the id of a Store app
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

std::vector<App> pinnedApps(IWICImagingFactory* wic, int iconPx);
// Brings the list up to date. True if anything changed.
bool refreshApps(std::vector<App>& apps, HWND self, IWICImagingFactory* wic, int iconPx);
void showApp(App& a, HWND front);
void startApp(const App& a);
void closeApp(const App& a);
