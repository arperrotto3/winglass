#include "paint.h"
#include <algorithm>
#include <d2d1helper.h>
using namespace D2D1;

HRESULT Painter::init() {
    HRESULT hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(write.put()));
    if (FAILED(hr)) return hr;
    auto make = [&](IDWriteTextFormat** f, DWRITE_FONT_WEIGHT w, float size) {
        HRESULT r = write->CreateTextFormat(L"Segoe UI", nullptr, w, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"", f);
        if (SUCCEEDED(r)) {
            (*f)->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            (*f)->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            (*f)->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        }
        return r;
    };
    if (FAILED(hr = make(label.put(), DWRITE_FONT_WEIGHT_NORMAL, 13))) return hr;
    if (FAILED(hr = make(title.put(), DWRITE_FONT_WEIGHT_NORMAL, 12.5f))) return hr;
    if (FAILED(hr = make(head.put(), DWRITE_FONT_WEIGHT_SEMI_BOLD, 17))) return hr;
    if (FAILED(hr = make(search.put(), DWRITE_FONT_WEIGHT_NORMAL, 17))) return hr;
    search->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
    head->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
    title->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
    DWRITE_TRIMMING cut{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
    Com<IDWriteInlineObject> dots;
    if (SUCCEEDED(write->CreateEllipsisTrimmingSign(title.p, dots.put()))) title->SetTrimming(&cut, dots.p);
    return S_OK;
}

void Painter::pane(ID2D1RenderTarget* rt, float W, float H) {
    auto linear = [&](D2D1_POINT_2F from, D2D1_POINT_2F to, std::initializer_list<D2D1_GRADIENT_STOP> stops, auto use) {
        Com<ID2D1GradientStopCollection> g;
        Com<ID2D1LinearGradientBrush> l;
        if (SUCCEEDED(rt->CreateGradientStopCollection(stops.begin(), (UINT32)stops.size(), g.put())) &&
            SUCCEEDED(rt->CreateLinearGradientBrush(LinearGradientBrushProperties(from, to), g.p, l.put()))) use(l.p);
    };

    // The body of the glass: lighter where light falls on it from above.
    D2D1_ROUNDED_RECT edge = RoundedRect(RectF(0, 0, W, H), 8, 8);
    linear({0, 0}, {0, H}, {{0, ColorF(accent.r, accent.g, accent.b, .17f)}, {std::min(.45f, 26 / H), ColorF(accent.r, accent.g, accent.b, .045f)}, {1, ColorF(accent.r, accent.g, accent.b, .08f)}},
           [&](ID2D1Brush* v) { rt->FillRoundedRectangle(edge, v); });
    // The rim: bright on top, almost nothing at the sides.
    linear({0, 0}, {0, H}, {{0, ColorF(1.f, 1.f, 1.f, .55f)}, {.5f, ColorF(1.f, 1.f, 1.f, .12f)}, {1, ColorF(1.f, 1.f, 1.f, .22f)}},
           [&](ID2D1Brush* g) { rt->DrawRoundedRectangle(RoundedRect(RectF(.5f, .5f, W - .5f, H - .5f), 7.5f, 7.5f), g, 1); });
}
