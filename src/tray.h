// The icons other programs keep in the notification area.
//
// Programs hand them to the window called Shell_TrayWnd. While this is on there is a second one of
// that name above the one of Windows. It takes a note of every icon and passes everything on, so the
// taskbar of Windows always knows as much as we do, and nothing is lost when WinGlass ends.
#pragma once
#include "common.h"
#include <wincodec.h>

struct TrayIcon {
    HWND window = nullptr;
    UINT id = 0, callback = 0, version = 0;
    GUID guid{};
    bool hasGuid = false, hidden = false;
    std::wstring tip, key; // the key is the program and the number of its icon
    Com<IWICBitmap> icon;
    unsigned serial = 0;   // changes with the picture
};
void listenForTray(bool on, HWND tell, UINT message);
std::vector<TrayIcon> trayIcons();
enum class TrayClick { Left, Double, Right };
void clickTray(const TrayIcon& i, TrayClick what);
HWND windowsTray(); // the real one
extern const wchar_t* const OUR_TRAY;
