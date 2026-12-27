#include "paint.h"
#include <algorithm>
#include <d2d1helper.h>
using namespace D2D1;

int Scene::hit(float x) const {
    if (x < 0 || x > width.x) return NONE;
    if (x < PAD + CELL) return START;
    if (x > width.x - PAD - CLOCK_W) return CLOCK;
    if (x > width.x - PAD - CLOCK_W - CELL) return QUICK;
    for (size_t i = 0; i < apps.size(); i++)
        if (std::fabs(x - apps[i].x) <= CELL / 2 * apps[i].size.x && !apps[i].gone) return (int)i;
    return NONE;
}
void Scene::aim() {
    float w = PAD * 2 + CELL * 2 + CLOCK_W + 16;
    for (auto& a : apps) w += CELL * a.size.to;
    width.to = w;
    int on = inside ? hit(mouseX) : NONE;
    auto near_ = [&](float x) {
        if (!inside) return 1.f;
        float d = std::fabs(mouseX - x) / (CELL * 1.6f);
        return d >= 1 ? 1.f : 1 + 0.32f * (0.5f + 0.5f * std::cos(3.14159f * d));
    };
    for (size_t i = 0; i < apps.size(); i++) {
        App& a = apps[i];
        a.zoom.to = near_(a.x);
        a.press.to = pressed == (int)i ? 1.f : 0.f;
        bool front_ = std::find(a.windows.begin(), a.windows.end(), front) != a.windows.end();
        a.mark.to = a.windows.empty() ? 0.f : front_ ? 18.f : a.windows.size() > 1 ? 9.f : 5.f;
    }
    start.to = near_(startX());
    startPress.to = pressed == START;
    quick.to = near_(quickX());
    quickPress.to = pressed == QUICK;
    float x = on == START ? startX() : on == QUICK ? quickX() : on == CLOCK ? clockX() : on >= 0 ? apps[on].x : -1;
    if (x >= 0) {
        // The light appears in place, and slides only from one neighbour to the next.
        if (tileA.x < 0.02f && tileA.to == 0) tileX.jump(x);
        tileX.to = x;
    }
    tileA.to = x >= 0;
    glow.to = inside;
}
void Scene::step(float dt) {
    aim();
    for (Spring* s : {&start, &startPress, &quick, &quickPress, &width, &tileX, &tileA, &glow}) s->step(dt);
    float x = PAD + CELL + 8;
    for (auto& a : apps) {
        for (Spring* s : {&a.size, &a.zoom, &a.press, &a.hop, &a.mark}) s->step(dt);
        float w = CELL * std::max(0.f, a.size.x);
        a.x = x + w / 2;
        x += w;
    }
    apps.erase(std::remove_if(apps.begin(), apps.end(), [](const App& a) { return a.gone && a.size.x < 0.01f; }), apps.end());
}
bool Scene::still() const {
    for (const Spring* s : {&start, &startPress, &quick, &quickPress, &width, &tileX, &tileA, &glow})
        if (!s->rest()) return false;
    return std::all_of(apps.begin(), apps.end(), [](const App& a) { return a.size.rest() && a.zoom.rest() && a.press.rest() && a.hop.rest() && a.mark.rest(); });
}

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
    if (FAILED(hr = make(time.put(), DWRITE_FONT_WEIGHT_SEMI_BOLD, 13.5f))) return hr;
    if (FAILED(hr = make(date.put(), DWRITE_FONT_WEIGHT_NORMAL, 11.5f))) return hr;
    return make(letter.put(), DWRITE_FONT_WEIGHT_SEMI_BOLD, 15);
}

void Painter::draw(ID2D1RenderTarget* rt, Scene& s, const SYSTEMTIME& now) {
    D2D1_MATRIX_3X2_F base;
    rt->GetTransform(&base);
    auto world = Matrix3x2F::ReinterpretBaseType(&base);
    const float W = s.width.x, H = BAR_H, mid = H / 2;
    Com<ID2D1SolidColorBrush> b;
    if (FAILED(rt->CreateSolidColorBrush(ColorF(1.f, 1.f, 1.f, 1.f), b.put()))) return;
    auto white = [&](float a) { b->SetColor(ColorF(1.f, 1.f, 1.f, std::clamp(a, 0.f, 1.f))); return b.p; };
    auto box = [](float cx, float cy, float w, float h, float r) { return RoundedRect(RectF(cx - w / 2, cy - h / 2, cx + w / 2, cy + h / 2), r, r); };
    auto linear = [&](D2D1_POINT_2F from, D2D1_POINT_2F to, std::initializer_list<D2D1_GRADIENT_STOP> stops, auto use) {
        Com<ID2D1GradientStopCollection> g;
        Com<ID2D1LinearGradientBrush> l;
        if (SUCCEEDED(rt->CreateGradientStopCollection(stops.begin(), (UINT32)stops.size(), g.put())) &&
            SUCCEEDED(rt->CreateLinearGradientBrush(LinearGradientBrushProperties(from, to), g.p, l.put()))) use(l.p);
    };

    // The body of the glass: lighter where light falls on it from above.
    D2D1_ROUNDED_RECT edge = RoundedRect(RectF(0, 0, W, H), 8, 8);
    linear({0, 0}, {0, H}, {{0, ColorF(1.f, 1.f, 1.f, .16f)}, {.45f, ColorF(1.f, 1.f, 1.f, .04f)}, {1, ColorF(1.f, 1.f, 1.f, .07f)}},
           [&](ID2D1Brush* g) { rt->FillRoundedRectangle(edge, g); });
    // The reflection under the pointer.
    if (s.glow.x > .01f) {
        Com<ID2D1GradientStopCollection> g;
        Com<ID2D1RadialGradientBrush> r;
        D2D1_GRADIENT_STOP st[] = {{0, ColorF(1.f, 1.f, 1.f, .20f * s.glow.x)}, {1, ColorF(1.f, 1.f, 1.f, 0.f)}};
        if (SUCCEEDED(rt->CreateGradientStopCollection(st, 2, g.put())) &&
            SUCCEEDED(rt->CreateRadialGradientBrush(RadialGradientBrushProperties(Point2F(s.mouseX, 0), Point2F(0, 0), 130, 60), g.p, r.put())))
            rt->FillRoundedRectangle(edge, r.p);
    }
    // The rim: bright on top, almost nothing at the sides.
    linear({0, 0}, {0, H}, {{0, ColorF(1.f, 1.f, 1.f, .55f)}, {.5f, ColorF(1.f, 1.f, 1.f, .12f)}, {1, ColorF(1.f, 1.f, 1.f, .22f)}},
           [&](ID2D1Brush* g) { rt->DrawRoundedRectangle(RoundedRect(RectF(.5f, .5f, W - .5f, H - .5f), 7.5f, 7.5f), g, 1); });

    if (s.tileA.x > .01f) {
        bool wide = s.tileX.x > W - PAD - CLOCK_W;
        auto t = box(s.tileX.x, mid, wide ? CLOCK_W - 4 : CELL - 6, H - 14, 8);
        rt->FillRoundedRectangle(t, white(.13f * s.tileA.x));
        rt->DrawRoundedRectangle(t, white(.12f * s.tileA.x), 1);
    }

    // Scaled around the bottom of the icon, so it grows upwards.
    auto place = [&](float x, float zoom, float press, float lift) {
        float k = zoom * (1 - .16f * press);
        rt->SetTransform(Matrix3x2F::Scale(k, k, Point2F(0, ICON / 2)) * Matrix3x2F::Translation(x, mid - 1.5f - lift) * (*world));
    };
    place(s.startX(), s.start.x, s.startPress.x, 0);
    for (int i = 0; i < 4; i++)
        rt->FillRoundedRectangle(box(i % 2 ? 5.6f : -5.6f, i / 2 ? 5.6f : -5.6f, 9, 9, 3), white(i == 0 ? 1.f : .86f));

    place(s.quickX(), s.quick.x, s.quickPress.x, 0);
    for (int i = 0; i < 2; i++) {
        float y = i ? 5.f : -5.f, knob = i ? 4.f : -4.f;
        rt->FillRoundedRectangle(box(0, y, 20, 2, 1), white(.55f));
        rt->FillEllipse(Ellipse(Point2F(knob, y), 3.8f, 3.8f), white(1));
    }

    for (auto& a : s.apps) {
        float k = std::max(0.f, a.size.x);
        place(a.x, a.zoom.x * k, a.press.x, a.hop.x);
        auto r = RectF(-ICON / 2, -ICON / 2, ICON / 2, ICON / 2);
        if (!a.bitmap && a.icon) rt->CreateBitmapFromWicBitmap(a.icon.p, nullptr, a.bitmap.put());
        float alpha = std::min(1.f, k);
        if (a.bitmap) {
            rt->DrawBitmap(a.bitmap.p, r, alpha, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
        } else {
            // No icon: its first letter, in a colour of its own.
            unsigned h = 0;
            for (wchar_t c : a.key) h = h * 31 + c;
            const UINT32 colours[] = {0x4C8DFF, 0xFF6B6B, 0x2FBF8F, 0xF5A623, 0x9B6BFF, 0x27B5D6};
            b->SetColor(ColorF(colours[h % 6], alpha));
            rt->FillRoundedRectangle(RoundedRect(r, 8, 8), b.p);
            if (!a.name.empty()) {
                wchar_t up = a.name[0];
                CharUpperBuffW(&up, 1);
                rt->DrawText(&up, 1, letter.p, r, white(alpha));
            }
        }
        rt->SetTransform(base);
        if (a.mark.x > .3f) {
            bool wide = a.mark.x > 12;
            rt->FillRoundedRectangle(box(a.x, H - 5.5f, a.mark.x, 3, 1.5f), white((wide ? .95f : .6f) * alpha));
        }
    }
    rt->SetTransform(base);

    wchar_t t[64], d[64];
    GetTimeFormatEx(LOCALE_NAME_USER_DEFAULT, TIME_NOSECONDS, &now, nullptr, t, 64);
    GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, 0, &now, L"ddd, MMM d", d, 64, nullptr);
    float l = W - PAD - CLOCK_W;
    rt->DrawText(t, lstrlenW(t), time.p, RectF(l, 9, l + CLOCK_W, 29), white(1));
    rt->DrawText(d, lstrlenW(d), date.p, RectF(l, 27, l + CLOCK_W, 46), white(.78f));
}
