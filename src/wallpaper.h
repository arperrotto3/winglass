// The colours of the wallpaper.
#pragma once
#include "common.h"
#include <wincodec.h>
struct Palette {
    Rgb tint{.11f, .11f, .125f}; // dark, for the glass
    Rgb accent{1, 1, 1};         // bright, for what is active
};
bool wallpaperChanged(); // since the last time it was asked
Palette wallpaperColours(IWICImagingFactory* wic);
