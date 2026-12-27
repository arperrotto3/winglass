// The settings: sliders and switches. Everything changes at once, so you see what you get.
#include "app.h"
#include <algorithm>
using namespace D2D1;

namespace {
struct Row {
    const wchar_t* name;
    float* value = nullptr; // a slider from lo to hi
    float lo = 0, hi = 1;
    bool* on = nullptr;     // or a switch
    int special = 0;        // 1 glass, 2 start with Windows
};
std::vector<Row> rows() {
    auto& s = app.set;
    return {
        {L"Glass", nullptr, 0, 1, nullptr, 1},
        {L"Tint", &s.tint},
        {L"Size", &s.size, .8f, 1.4f},
        {L"Bounce", &s.bounce},
        {L"Icon zoom", &s.magnify, 0, .4f},
        {L"Colors from wallpaper", nullptr, 0, 1, &s.wallpaper},
        {L"PC stats", nullptr, 0, 1, &s.stats},
        {L"Claude usage", nullptr, 0, 1, &s.claude},
        {L"Apps button", nullptr, 0, 1, &s.appsButton},
        {L"Tray icons", nullptr, 0, 1, &s.tray},
        {L"Bar on every screen", nullptr, 0, 1, &s.allScreens},
        {L"WinGlass Start menu", nullptr, 0, 1, &s.ownStart},
        {L"Windows key opens it", nullptr, 0, 1, &s.winKey},
        {L"Hide the Windows taskbar", nullptr, 0, 1, &s.replace},
        {L"Start with Windows", nullptr, 0, 1, nullptr, 2},
    };
}
const float RH = 36, TOP = 58, SIDE = 20, TRACK = 150;
}

void SettingsPanel::toggle(Bar& from, float centre) {
    if (want) return close();
    app.closePanels(this);
    W = 400;
    H = TOP + RH * rows().size() + 14;
    knobs.clear();
    active = -1;
    open(from, centre);
}
bool SettingsPanel::moving(float dt) {
    auto all = rows();
    bool fresh = knobs.size() != all.size();
    if (fresh) knobs.assign(all.size(), Spring(0, 520, 40));
    bool more = false;
    for (size_t i = 0; i < all.size(); i++) {
        auto& r = all[i];
        knobs[i].to = r.value ? (*r.value - r.lo) / (r.hi - r.lo) : r.special == 1 ? (float)app.set.glass : r.special == 2 ? autostart() : *r.on;
        if (fresh) knobs[i].jump(knobs[i].to);
        knobs[i].step(dt);
        more |= !knobs[i].rest();
    }
    return more;
}
void SettingsPanel::paint(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* b, float k) {
    auto& p = app.paint;
    auto white = [&](float o) { b->SetColor(ColorF(1.f, 1.f, 1.f, o * k)); return b; };
    auto accent = [&](float o) { b->SetColor(ColorF(p.r.x, p.g.x, p.b.x, o * k)); return b; };
    dc->DrawText(L"WinGlass", 8, p.head.p, RectF(SIDE, 14, W, 46), white(1));
    auto all = rows();
    for (size_t i = 0; i < all.size() && i < knobs.size(); i++) {
        auto& r = all[i];
        float y = TOP + i * RH, c = y + RH / 2, right = W - SIDE, v = knobs[i].x;
        if (my >= y && my < y + RH && active < 0) dc->FillRoundedRectangle(RoundedRect(RectF(8, y + 1, W - 8, y + RH - 1), 7, 7), white(.06f));
        dc->DrawText(r.name, lstrlenW(r.name), p.title.p, RectF(SIDE, y, W - 180, y + RH), white(.95f));
        if (r.value) {
            float l = right - TRACK, x = l + TRACK * std::clamp(v, 0.f, 1.f);
            dc->FillRoundedRectangle(RoundedRect(RectF(l, c - 2, right, c + 2), 2, 2), white(.22f));
            dc->FillRoundedRectangle(RoundedRect(RectF(l, c - 2, x, c + 2), 2, 2), accent(1));
            dc->FillEllipse(Ellipse({x, c}, active == (int)i ? 9.f : 7.5f, active == (int)i ? 9.f : 7.5f), white(1));
        } else if (r.special == 1) {
            const wchar_t* names[] = {L"Frosted", L"Clear", L"Win 11"};
            float w = 62, l = right - w * 3;
            dc->FillRoundedRectangle(RoundedRect(RectF(l, c - 13, right, c + 13), 7, 7), white(.1f));
            dc->FillRoundedRectangle(RoundedRect(RectF(l + v * w + 2, c - 11, l + v * w + w - 2, c + 11), 6, 6), white(.24f));
            for (int n = 0; n < 3; n++) dc->DrawText(names[n], lstrlenW(names[n]), p.label.p, RectF(l + n * w, c - 13, l + n * w + w, c + 13), white(app.set.glass == n ? 1.f : .7f));
        } else {
            auto t = RoundedRect(RectF(right - 38, c - 10, right, c + 10), 10, 10);
            float o = std::clamp(v, 0.f, 1.f);
            dc->FillRoundedRectangle(t, white(.18f));
            dc->FillRoundedRectangle(t, accent(.85f * o));
            b->SetColor(ColorF(1 - .85f * o, 1 - .85f * o, 1 - .82f * o, k)); // dark on the bright side
            dc->FillEllipse(Ellipse({right - 28 + 18 * v, c}, 7, 7), b);
        }
    }
}
void SettingsPanel::press() {
    auto all = rows();
    int i = (int)std::floor((my - TOP) / RH);
    active = i >= 0 && i < (int)all.size() && all[i].value && mx > W - SIDE - TRACK - 12 ? i : -1;
    if (active >= 0) drag();
}
void SettingsPanel::drag() {
    if (active < 0) return;
    auto r = rows()[active];
    *r.value = r.lo + (r.hi - r.lo) * std::clamp((mx - (W - SIDE - TRACK)) / TRACK, 0.f, 1.f);
    // The size of everything changes only when the slider is let go; it would move away under the pointer.
    if (r.value != &app.set.size) app.apply();
    dirty = true;
}
void SettingsPanel::release() {
    auto all = rows();
    int i = (int)std::floor((my - TOP) / RH), was = active;
    active = -1;
    dirty = true;
    if (was >= 0) {
        if (all[was].value == &app.set.size) app.rebuild = true;
    } else if (i >= 0 && i < (int)all.size()) {
        auto& r = all[i];
        if (r.special == 1) {
            int n = (int)std::floor((mx - (W - SIDE - 186)) / 62);
            if (n >= 0 && n < 3) app.set.glass = n;
        } else if (r.special == 2) {
            setAutostart(!autostart());
        } else if (r.on) {
            if (r.on == &app.set.replace) app.setReplace(!*r.on);
            else *r.on = !*r.on;
            if (r.on == &app.set.allScreens) app.rebuild = true;
        }
    }
    app.apply();
    app.set.save();
}
