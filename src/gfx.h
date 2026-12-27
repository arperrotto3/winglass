// The graphics card, and the see-through surfaces our windows draw on.
#pragma once
#include "common.h"
#include <d2d1_1.h>
#include <d3d11.h>
#include <dcomp.h>
#include <dxgi1_2.h>

struct Surface {
    Com<IDXGISwapChain1> swap;
    Com<ID2D1Bitmap1> target;
    Com<IDCompositionTarget> compTarget;
    Com<IDCompositionVisual> visual;
    int w = 0, h = 0;
    void drop() { target.reset(); visual.reset(); compTarget.reset(); swap.reset(); }
};
struct Gfx {
    Com<ID2D1Factory1> d2d;
    Com<ID3D11Device> d3d;
    Com<IDXGIDevice1> dxgi;
    Com<IDXGIFactory2> factory;
    Com<IDCompositionDevice> comp;
    Com<ID2D1DeviceContext> dc;
    HRESULT init(); // drop every surface before calling this again
    HRESULT make(Surface& s, HWND hwnd, int w, int h);
    void begin(Surface& s, float scale);
    HRESULT end(Surface& s, bool wait); // wait: for the next refresh of the screen
};
// 0 frosted, 1 clear, 2 the material of Windows 11. `strength` is how much of the colour covers the blur.
void glass(HWND hwnd, int style, Rgb colour, float strength);
