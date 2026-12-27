#include "paint.h"
#include <algorithm>
#include <d2d1_1.h>
#include <d2d1helper.h>
using namespace D2D1;

bool Scene::group(bool ai, float& x, float& w) const {
    size_t first = 0, n = 0;
    for (size_t i = 0; i < gauges.size(); i++) if (gauges[i].ai == ai) { if (!n++) first = i; }
    w = n * GAUGE;
    x = gaugesL() + first * GAUGE + w / 2;
    return n > 0;
}
void Scene::read(const Readings& r, bool stats, bool claude) {
    std::vector<Gauge> now;
    auto add = [&](const wchar_t* label, float v, bool ai, bool degrees) {
        if (v < 0) return;
        Gauge g;
        for (auto& o : gauges) if (o.label == label && o.ai == ai) g = o;
        g.label = label;
        g.ai = ai;
        g.text = std::to_wstring((int)std::lround(v)) + (degrees ? L"\x00B0" : L"%");
        g.level.to = std::round(v) / 100;
        // Small changes are not worth a movement, with everything that has to be drawn for it.
        if (std::fabs(g.level.to - g.level.x) < .05f) g.level.jump(g.level.to);
        now.push_back(g);
    };
    if (stats) {
        add(L"CPU", r.cpu, false, false);
        add(L"RAM", r.ram, false, false);
        add(L"GPU", r.gpu, false, false);
        add(L"TEMP", r.gpuTemp, false, true);
    }
    if (claude) {
        add(L"5 HR", r.five, true, false);
        add(L"WEEK", r.week, true, false);
    }
    gauges.swap(now);
}
int Scene::hit(float x) const {
    if (x < 0 || x > width.x) return NONE;
    if (x < PAD + CELL) return START;
    if (appsButton && x < PAD + CELL * 2) return APPS;
    if (update && std::fabs(x - updateX()) <= TRAYW / 2) return UPDATE;
    for (int i = chevron ? -1 : 0; i < (int)tray.size(); i++) if (std::fabs(x - trayX(i)) <= TRAYW / 2) return i < 0 ? CHEVRON : TRAY - i;
    if (x > width.x - PAD - CLOCK_W) return CLOCK;
    if (x > width.x - PAD - CLOCK_W - CELL) return QUICK;
    for (bool ai : {false, true}) {
        float m, w;
        if (group(ai, m, w) && std::fabs(x - m) <= w / 2) return ai ? CLAUDE : STATS;
    }
    for (size_t i = 0; i < apps.size(); i++)
        if (std::fabs(x - apps[i].x) <= CELL / 2 * apps[i].size.x && !apps[i].gone) return (int)i;
    return NONE;
}
void Scene::aim() {
    float w = PAD * 2 + CELL * (appsButton ? 3 : 2) + CLOCK_W + 16 + trayW() + gauges.size() * GAUGE + (gauges.empty() ? 0 : 4);
    for (auto& a : apps) w += CELL * a.size.to;
    width.to = w;
    int on = inside && drag.empty() ? hit(mouseX) : NONE;
    auto near_ = [&](float x) {
        if (!inside) return 1.f;
        float d = std::fabs(mouseX - x) / (CELL * 1.6f);
        return d >= 1 ? 1.f : 1 + magnify * (0.5f + 0.5f * std::cos(3.14159f * d));
    };
    // The nearer the pointer, the higher. Without any zoom they still nod a little.
    auto rise = [&](float zoom) { return inside && zoom > 1.001f ? 5 * (zoom - 1) / std::max(.05f, magnify) : 0.f; };
    for (size_t i = 0; i < apps.size(); i++) {
        App& a = apps[i];
        a.zoom.to = drag.empty() ? near_(a.x) : a.key == drag ? 1 + magnify * .7f : 1.f;
        a.lift.to = rise(a.zoom.to);
        a.press.to = pressed == (int)i ? 1.f : 0.f;
        bool front_ = std::find(a.windows.begin(), a.windows.end(), front) != a.windows.end();
        a.mark.to = a.windows.empty() ? 0.f : front_ ? 18.f : a.windows.size() > 1 ? 9.f : 5.f;
    }
    start.to = near_(startX());
    startPress.to = pressed == START;
    grid.to = near_(gridX());
    gridPress.to = pressed == APPS;
    quick.to = near_(quickX());
    quickPress.to = pressed == QUICK;
    startLift.to = rise(start.to), gridLift.to = rise(grid.to), quickLift.to = rise(quick.to);
    float gx, gw;
    float wide = on == CLOCK ? CLOCK_W - 4 : CELL - 6;
    float x = on == START ? startX() : on == QUICK ? quickX() : on == CLOCK ? clockX() : on >= 0 ? apps[on].x : -1;
    if ((on == STATS || on == CLAUDE) && group(on == CLAUDE, gx, gw)) x = gx, wide = gw - 2;
    if (on == APPS) x = gridX();
    if (on == UPDATE) x = updateX(), wide = TRAYW - 2;
    if (on == CHEVRON || (on <= TRAY && on != NONE)) x = trayX(on == CHEVRON ? -1 : TRAY - on), wide = TRAYW - 2;
    if (x >= 0) {
        // The light appears in place, and slides only from one neighbour to the next.
        if (tileA.x < 0.02f && tileA.to == 0) tileX.jump(x), tileW.jump(wide);
        tileX.to = x;
        tileW.to = wide;
    }
    tileA.to = x >= 0;
    glow.to = inside;
}
void Scene::step(float dt) {
    aim();
    for (Spring* s : {&startLift, &gridLift, &quickLift, &start, &startPress, &grid, &gridPress, &quick, &quickPress, &width, &tileX, &tileW, &tileA, &glow, &volume, &volumeA}) s->step(dt);
    for (auto& g : gauges) g.level.step(dt);
    float x = appsL();
    for (auto& a : apps) {
        for (Spring* s : {&a.size, &a.lift, &a.zoom, &a.press, &a.hop, &a.mark, &a.slide, &a.seen}) s->step(dt);
        float w = CELL * std::max(0.f, a.size.x);
        a.x = x + w / 2;
        x += w;
    }
    if (!drag.empty()) {
        // Whoever is dragged past makes room, and glides over to its new place.
        for (size_t i = 0; i < apps.size(); i++) {
            if (apps[i].key != drag) continue;
            if (i && mouseX < apps[i - 1].x) {
                apps[i - 1].slide.x -= CELL;
                std::swap(apps[i - 1], apps[i]);
            } else if (i + 1 < apps.size() && mouseX > apps[i + 1].x) {
                apps[i + 1].slide.x += CELL;
                std::swap(apps[i + 1], apps[i]);
            }
            break;
        }
        x = appsL();
        for (auto& a : apps) {
            float w = CELL * std::max(0.f, a.size.x);
            a.x = x + w / 2;
            x += w;
            if (a.key == drag) a.slide.jump(std::clamp(mouseX, appsL(), std::max(appsL(), trayL() - 8)) - a.x), a.slide.to = 0;
        }
    }
    apps.erase(std::remove_if(apps.begin(), apps.end(), [](const App& a) { return a.gone && a.size.x < 0.01f; }), apps.end());
}
bool Scene::still() const {
    for (const Spring* s : {&startLift, &gridLift, &quickLift, &start, &startPress, &grid, &gridPress, &quick, &quickPress, &width, &tileX, &tileW, &tileA, &glow, &volume, &volumeA})
        if (!s->rest()) return false;
    for (auto& g : gauges) if (!g.level.rest()) return false;
    return std::all_of(apps.begin(), apps.end(), [](const App& a) { return a.size.rest() && a.zoom.rest() && a.lift.rest() && a.press.rest() && a.hop.rest() && a.mark.rest() && a.slide.rest() && a.seen.rest(); });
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
    if (FAILED(hr = make(letter.put(), DWRITE_FONT_WEIGHT_SEMI_BOLD, 15))) return hr;
    if (FAILED(hr = make(label.put(), DWRITE_FONT_WEIGHT_NORMAL, 13))) return hr;
    if (FAILED(hr = make(title.put(), DWRITE_FONT_WEIGHT_NORMAL, 12.5f))) return hr;
    if (FAILED(hr = make(tiny.put(), DWRITE_FONT_WEIGHT_SEMI_BOLD, 8.5f))) return hr;
    if (FAILED(hr = make(value.put(), DWRITE_FONT_WEIGHT_SEMI_BOLD, 12.5f))) return hr;
    if (FAILED(hr = make(head.put(), DWRITE_FONT_WEIGHT_SEMI_BOLD, 17))) return hr;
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
    linear({0, 0}, {0, H}, {{0, ColorF(r.x, g.x, b.x, .17f)}, {std::min(.45f, 26 / H), ColorF(r.x, g.x, b.x, .045f)}, {1, ColorF(r.x, g.x, b.x, .08f)}},
           [&](ID2D1Brush* v) { rt->FillRoundedRectangle(edge, v); });
    // The rim: bright on top, almost nothing at the sides.
    linear({0, 0}, {0, H}, {{0, ColorF(1.f, 1.f, 1.f, .55f)}, {.5f, ColorF(1.f, 1.f, 1.f, .12f)}, {1, ColorF(1.f, 1.f, 1.f, .22f)}},
           [&](ID2D1Brush* g) { rt->DrawRoundedRectangle(RoundedRect(RectF(.5f, .5f, W - .5f, H - .5f), 7.5f, 7.5f), g, 1); });
}
void Painter::picture(ID2D1RenderTarget* rt, ID2D1Bitmap* b, D2D1_RECT_F r, float alpha) {
    Com<ID2D1DeviceContext> dc;
    if (SUCCEEDED(rt->QueryInterface(__uuidof(ID2D1DeviceContext), dc.pv()))) dc->DrawBitmap(b, r, alpha, D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC);
    else rt->DrawBitmap(b, r, alpha, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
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
    pane(rt, W, H);
    D2D1_ROUNDED_RECT edge = RoundedRect(RectF(0, 0, W, H), 8, 8);
    // The reflection under the pointer.
    if (s.glow.x > .01f) {
        Com<ID2D1GradientStopCollection> g;
        Com<ID2D1RadialGradientBrush> r;
        D2D1_GRADIENT_STOP st[] = {{0, ColorF(1.f, 1.f, 1.f, .20f * s.glow.x)}, {1, ColorF(1.f, 1.f, 1.f, 0.f)}};
        if (SUCCEEDED(rt->CreateGradientStopCollection(st, 2, g.put())) &&
            SUCCEEDED(rt->CreateRadialGradientBrush(RadialGradientBrushProperties(Point2F(s.mouseX, 0), Point2F(0, 0), 130, 60), g.p, r.put())))
            rt->FillRoundedRectangle(edge, r.p);
    }
    if (s.tileA.x > .01f) {
        auto t = box(s.tileX.x, mid, s.tileW.x, H - 14, 8);
        rt->FillRoundedRectangle(t, white(.13f * s.tileA.x));
        rt->DrawRoundedRectangle(t, white(.12f * s.tileA.x), 1);
    }

    // Scaled around the bottom of the icon, so it grows upwards.
    auto place = [&](float x, float zoom, float press, float lift) {
        float k = zoom * (1 - .16f * press);
        float y = mid - 1.5f - lift + (zoom - 1) * 21; // the bounce needs a little room above
        if (std::fabs(k - 1) < .002f && lift == 0) {
            // At rest on whole pixels, or every edge would be blurred.
            float sx = world->_11, sy = world->_22;
            x = (std::round((x - ICON / 2) * sx + world->_31) - world->_31) / sx + ICON / 2;
            y = (std::round((y - ICON / 2) * sy + world->_32) - world->_32) / sy + ICON / 2;
        }
        rt->SetTransform(Matrix3x2F::Scale(k, k, Point2F(0, ICON / 2)) * Matrix3x2F::Translation(x, y) * (*world));
    };
    place(s.startX(), s.start.x, s.startPress.x, s.startLift.x);
    for (int i = 0; i < 4; i++)
        rt->FillRoundedRectangle(box(i % 2 ? 5.6f : -5.6f, i / 2 ? 5.6f : -5.6f, 9, 9, 3), white(i == 0 ? 1.f : .86f));

    if (s.appsButton) {
        // A magnifier with a few apps in it.
        place(s.gridX(), s.grid.x, s.gridPress.x, s.gridLift.x);
        rt->DrawEllipse(Ellipse(Point2F(-2, -2), 9.2f, 9.2f), white(.95f), 2.2f);
        rt->DrawLine(Point2F(5, 5), Point2F(10.5f, 10.5f), white(.95f), 3);
        for (int i = 0; i < 4; i++) rt->FillRoundedRectangle(box(-2 + (i % 2 ? 2.7f : -2.7f), -2 + (i / 2 ? 2.7f : -2.7f), 3.8f, 3.8f, 1.2f), white(i == 0 ? 1.f : .75f));
    }
    place(s.quickX(), s.quick.x, s.quickPress.x, s.quickLift.x);
    for (int i = 0; i < 2; i++) {
        float y = i ? 5.f : -5.f, knob = i ? 4.f : -4.f;
        rt->FillRoundedRectangle(box(0, y, 20, 2, 1), white(.55f));
        rt->FillEllipse(Ellipse(Point2F(knob, y), 3.8f, 3.8f), white(1));
    }

    std::vector<App*> order;
    for (auto& a : s.apps) order.push_back(&a);
    // The dragged one is on top.
    std::stable_partition(order.begin(), order.end(), [&](App* a) { return a->key != s.drag; });
    for (App* at : order) {
        App& a = *at;
        float k = std::max(0.f, a.size.x), ax = a.x + a.slide.x;
        place(ax, a.zoom.x * k, a.press.x, a.hop.x + a.lift.x);
        auto r = RectF(-ICON / 2, -ICON / 2, ICON / 2, ICON / 2);
        if (!a.bitmap && a.icon) rt->CreateBitmapFromWicBitmap(a.icon.p, nullptr, a.bitmap.put());
        float alpha = std::min(1.f, k) * std::clamp(a.seen.x, 0.f, 1.f);
        if (a.bitmap) {
            picture(rt, a.bitmap.p, r, alpha);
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
            b->SetColor(wide ? ColorF(this->r.x, this->g.x, this->b.x, alpha) : ColorF(1.f, 1.f, 1.f, .6f * alpha));
            rt->FillRoundedRectangle(box(ax, H - 5.5f, a.mark.x, 3, 1.5f), b.p);
        }
    }
    rt->SetTransform(base);

    if (s.update) {
        // An arrow down into a tray: something new is ready.
        float x = s.updateX();
        b->SetColor(ColorF(this->r.x, this->g.x, this->b.x, 1.f));
        rt->DrawEllipse(Ellipse(Point2F(x, mid), 9.5f, 9.5f), b.p, 1.7f);
        rt->DrawLine(Point2F(x, mid - 5), Point2F(x, mid + 4), b.p, 1.7f);
        rt->DrawLine(Point2F(x - 3.5f, mid + 1), Point2F(x, mid + 4.5f), b.p, 1.7f);
        rt->DrawLine(Point2F(x + 3.5f, mid + 1), Point2F(x, mid + 4.5f), b.p, 1.7f);
    }
    if (s.chevron) {
        float x = s.trayX(-1), up = s.pressed == Scene::CHEVRON ? 1.f : 0.f;
        rt->DrawLine(Point2F(x - 5, mid + 2 - up), Point2F(x, mid - 3 - up), white(.85f), 1.8f);
        rt->DrawLine(Point2F(x, mid - 3 - up), Point2F(x + 5, mid + 2 - up), white(.85f), 1.8f);
    }
    for (int i = 0; i < (int)s.tray.size(); i++) {
        auto& t = s.tray[i];
        if (!t.bitmap && t.icon) rt->CreateBitmapFromWicBitmap(t.icon.p, nullptr, t.bitmap.put());
        float x = s.trayX(i), r_ = s.pressed == Scene::TRAY - i ? 7.5f : 9;
        if (t.bitmap) picture(rt, t.bitmap.p, RectF(x - r_, mid - r_, x + r_, mid + r_), 1);
    }
    for (size_t i = 0; i < s.gauges.size(); i++) {
        auto& u = s.gauges[i];
        float x = s.gaugesL() + i * GAUGE + GAUGE / 2, v = std::clamp(u.level.x, 0.f, 1.f), full = GAUGE - 14;
        auto r_ = [&](float top, float bottom) { return RectF(x - GAUGE / 2, top, x + GAUGE / 2, bottom); };
        rt->DrawText(u.label.c_str(), (UINT32)u.label.size(), tiny.p, r_(9, 20), white(.62f));
        rt->DrawText(u.text.c_str(), (UINT32)u.text.size(), value.p, r_(19, 36), white(.97f));
        rt->FillRoundedRectangle(box(x, 41, full, 3, 1.5f), white(.2f));
        // Nearly full is worth a warning. Claude has a colour of its own, to tell the two groups apart.
        if (u.level.to >= .85f) b->SetColor(ColorF(1.f, .45f, .35f, 1.f));
        else if (u.ai) b->SetColor(ColorF(1.f, .72f, .5f, 1.f));
        else b->SetColor(ColorF(this->r.x, this->g.x, this->b.x, 1.f));
        if (v > .02f) rt->FillRoundedRectangle(RoundedRect(RectF(x - full / 2, 39.5f, x - full / 2 + full * v, 42.5f), 1.5f, 1.5f), b.p);
    }

    wchar_t t[64], d[64];
    GetTimeFormatEx(LOCALE_NAME_USER_DEFAULT, TIME_NOSECONDS, &now, nullptr, t, 64);
    GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, 0, &now, L"ddd, MMM d", d, 64, nullptr);
    float l = W - PAD - CLOCK_W, clock = 1 - std::clamp(s.volumeA.x, 0.f, 1.f);
    rt->DrawText(t, lstrlenW(t), time.p, RectF(l, 9, l + CLOCK_W, 29), white(clock));
    rt->DrawText(d, lstrlenW(d), date.p, RectF(l, 27, l + CLOCK_W, 46), white(.78f * clock));
    if (s.volumeA.x > .01f) {
        // For a moment the clock makes way for the volume.
        float o = std::min(1.f, s.volumeA.x), full = CLOCK_W - 16, v = std::clamp(s.volume.x, 0.f, 1.f), cx = l + CLOCK_W / 2;
        wchar_t p[24];
        if (s.muted) lstrcpyW(p, L"Muted");
        else wsprintfW(p, L"%d%%", (int)std::lround(std::clamp(s.volume.to, 0.f, 1.f) * 100));
        rt->DrawText(p, lstrlenW(p), time.p, RectF(l, 9, l + CLOCK_W, 29), white(o));
        rt->FillRoundedRectangle(box(cx, 37, full, 4, 2), white(.25f * o));
        if (v > .01f) rt->FillRoundedRectangle(RoundedRect(RectF(cx - full / 2, 35, cx - full / 2 + full * v, 39), 2, 2), white((s.muted ? .4f : 1.f) * o));
    }
}
