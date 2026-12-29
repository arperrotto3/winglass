// Pinned and open programs, their icons, and how to start them.
#pragma once
#include "common.h"
#include <wincodec.h>

struct Pin { std::wstring key, id, name, launch; };
extern std::vector<Pin> pins; // the first time they are taken from the Windows taskbar
void loadPins();
void savePins();
bool isPinned(const std::wstring& key, const std::wstring& id);

Com<IWICBitmap> loadIcon(IWICImagingFactory* wic, const std::wstring& what); // takes a while; for other threads

// The key is the path of a program, or the id of a packaged one.
struct Open { HWND window; std::wstring key, id, launch, name; };
std::vector<Open> openWindows(); // the one used last first
void start(const std::wstring& launch);
void bring(const Open& o); // to the front
