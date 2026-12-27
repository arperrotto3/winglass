#include "gfx.h"
#include <d2d1helper.h>
#include <dwmapi.h>

HRESULT Gfx::init() {
    HRESULT hr = S_OK;
    if (!d2d && FAILED(hr = D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory1), nullptr, d2d.pv()))) return hr;
    if (dc) dc->SetTarget(nullptr);
    dc.reset(); comp.reset(); factory.reset(); dxgi.reset(); d3d.reset();
    hr = E_FAIL;
    for (auto type : {D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP})
        if (SUCCEEDED(hr = D3D11CreateDevice(nullptr, type, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION, d3d.put(), nullptr, nullptr))) break;
    if (FAILED(hr)) return hr;
    Com<IDXGIAdapter> adapter;
    Com<ID2D1Device> device;
    if (FAILED(hr = d3d->QueryInterface(__uuidof(IDXGIDevice1), dxgi.pv())) || FAILED(hr = dxgi->GetAdapter(adapter.put())) ||
        FAILED(hr = adapter->GetParent(__uuidof(IDXGIFactory2), factory.pv()))) return hr;
    dxgi->SetMaximumFrameLatency(1);
    if (FAILED(hr = d2d->CreateDevice(dxgi.p, device.put())) || FAILED(hr = device->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, dc.put()))) return hr;
    dc->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE); // coloured edges look wrong on glass
    return DCompositionCreateDevice(dxgi.p, __uuidof(IDCompositionDevice), comp.pv());
}
HRESULT Gfx::make(Surface& s, HWND hwnd, int w, int h) {
    s.drop();
    s.w = w;
    s.h = h;
    DXGI_SWAP_CHAIN_DESC1 d{};
    d.Width = w;
    d.Height = h;
    d.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    d.SampleDesc.Count = 1;
    d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    d.BufferCount = 2;
    d.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    d.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;
    HRESULT hr;
    if (FAILED(hr = factory->CreateSwapChainForComposition(d3d.p, &d, nullptr, s.swap.put())) || FAILED(hr = comp->CreateTargetForHwnd(hwnd, TRUE, s.compTarget.put())) ||
        FAILED(hr = comp->CreateVisual(s.visual.put()))) return hr;
    s.visual->SetContent(s.swap.p);
    s.compTarget->SetRoot(s.visual.p);
    if (FAILED(hr = comp->Commit())) return hr;
    Com<IDXGISurface> surface;
    if (FAILED(hr = s.swap->GetBuffer(0, __uuidof(IDXGISurface), surface.pv()))) return hr;
    D2D1_BITMAP_PROPERTIES1 p{};
    p.pixelFormat = {DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED};
    p.dpiX = p.dpiY = 96;
    p.bitmapOptions = D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW;
    return dc->CreateBitmapFromDxgiSurface(surface.p, &p, s.target.put());
}
void Gfx::begin(Surface& s, float scale) {
    dc->SetTarget(s.target.p);
    dc->BeginDraw();
    dc->SetTransform(D2D1::Matrix3x2F::Identity());
    dc->Clear(D2D1::ColorF(0.f, 0.f, 0.f, 0.f));
    dc->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale));
}
HRESULT Gfx::end(Surface& s, bool wait) {
    HRESULT hr = dc->EndDraw();
    dc->SetTarget(nullptr);
    return FAILED(hr) ? hr : s.swap->Present(wait ? 1 : 0, 0);
}

void glass(HWND hwnd, int style, Rgb c, float strength) {
    // The first two styles use a call that Microsoft does not document, but its own shell depends on.
    struct Accent { int state, flags; DWORD colour; int animation; };
    struct Data { int attribute; void* data; SIZE_T size; };
    using Set = BOOL(WINAPI*)(HWND, Data*);
    static auto call = reinterpret_cast<Set>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetWindowCompositionAttribute")));
    // 4 acrylic, 3 plain blur, 0 off. The colour is alpha, blue, green, red.
    auto byte = [](float v) { return (DWORD)std::lround((v < 0 ? 0 : v > 1 ? 1 : v) * 255); };
    float cover = style == 0 ? .1f + .8f * strength : .05f + .6f * strength;
    Accent a{style == 0 ? 4 : style == 1 ? 3 : 0, 0, byte(cover) << 24 | byte(c.b) << 16 | byte(c.g) << 8 | byte(c.r), 0};
    Data d{19, &a, sizeof a};
    if (call) call(hwnd, &d);
    MARGINS all{-1, -1, -1, -1};
    DwmExtendFrameIntoClientArea(hwnd, &all);
    DWORD v = 1;
    DwmSetWindowAttribute(hwnd, 20, &v, sizeof v); // dark
    v = 2;
    DwmSetWindowAttribute(hwnd, 33, &v, sizeof v); // round corners
    v = 0xFFFFFFFE;
    DwmSetWindowAttribute(hwnd, 34, &v, sizeof v); // no border: we draw our own
    v = style == 2 ? 3 : 1;
    DwmSetWindowAttribute(hwnd, 38, &v, sizeof v); // the material of Windows 11
}
