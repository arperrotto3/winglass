// Text, and the look of the glass.
#pragma once
#include "common.h"
#include <d2d1.h>
#include <dwrite.h>
struct Painter {
    Com<IDWriteFactory> write;
    Com<IDWriteTextFormat> label, title, head, search; // centred, and three from the left
    Rgb accent{1, 1, 1};
    HRESULT init();
    void pane(ID2D1RenderTarget* rt, float w, float h); // a sheet of glass: light from above, bright rim
};
