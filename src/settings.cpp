// The settings: sliders and switches. Everything changes at once, so you see what you get.
#include "app.h"
#include <algorithm>
using namespace D2D1;

namespace {
struct Row {
    const wchar_t* name;
    const wchar_t* says;     // what it does, shown below while the pointer is on it
    float* value = nullptr;  // a slider from lo to hi
    float lo = 0, hi = 1;
    bool* on = nullptr;      // or a switch; neither: start with Windows
    int* pick = nullptr;     // or one of three
    const wchar_t* names[3] = {};
};
std::vector<Row> rows() {
    auto& s = app.set;
    return {
        {L"Shortcut", L"The keys that open and close WinGlass", nullptr, 0, 1, nullptr, &s.shortcut, {SHORTCUTS[0].name, SHORTCUTS[1].name, SHORTCUTS[2].name}},
        {L"Glass", L"How the blur behind the window looks", nullptr, 0, 1, nullptr, &s.glass, {L"Frosted", L"Clear", L"Windows 11"}},
        {L"Tint", L"How much color covers the glass", &s.tint, 0, 1},
        {L"Size", L"The size of the launcher, the next time it opens", &s.size, .8f, 1.4f},
        {L"Colors from wallpaper", L"Glass and highlights take the colors of your wallpaper", nullptr, 0, 1, &s.wallpaper},
        {L"Find files too", L"Also searches the names of files in Desktop, Documents, Downloads, Pictures, Videos, Music and OneDrive", nullptr, 0, 1, &s.files},
        {L"Go to apps that are open", L"Shows the open window instead of starting the app again. Shift+Enter starts a new one", nullptr, 0, 1, &s.switchTo},
        {L"Start with Windows", L"WinGlass waits in the background after you sign in"},
    };
}
const float RH = 42, TOP = 66, SIDE = 24, TRACK = 240, SEG = 122, WIDE = 620;
int rowAt(float y) {
    int i = (int)std::floor((y - TOP) / RH);
    return i >= 0 && i < (int)rows().size() ? i : -1;
}
D2D1_RECT_F quit() { return RectF(WIDE - SIDE - 120, 18, WIDE - SIDE, 48); }
}

void SettingsPanel::toggle() {
    if (want) return close(true);
    app.launcher.close();
    W = WIDE;
    H = TOP + rows().size() * RH + 52;
    knobs.clear();
    active = -1;
    open(1);
}
bool SettingsPanel::moving(float dt) {
    auto all = rows();
    bool fresh = knobs.size() != all.size(), more = false;
    if (fresh) knobs.assign(all.size(), Spring(0, 520, 40));
    for (size_t i = 0; i < all.size(); i++) {
        auto& r = all[i];
        knobs[i].to = r.value ? (*r.value - r.lo) / (r.hi - r.lo) : r.pick ? (float)*r.pick : r.on ? *r.on : autostart();
        if (fresh) knobs[i].jump(knobs[i].to);
        knobs[i].step(dt);
        more |= !knobs[i].rest();
    }
    return more;
}
void SettingsPanel::paint(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* b, float k) {
    auto& p = app.paint;
    auto white = [&](float o) { b->SetColor(ColorF(1.f, 1.f, 1.f, o * k)); return b; };
    auto accent = [&](float o) { b->SetColor(ColorF(p.accent.r, p.accent.g, p.accent.b, o * k)); return b; };
    auto text = [&](const std::wstring& t, IDWriteTextFormat* f, D2D1_RECT_F r, float o) { dc->DrawText(t.c_str(), (UINT32)t.size(), f, r, white(o), D2D1_DRAW_TEXT_OPTIONS_CLIP); };
    text(L"WinGlass", p.head.p, RectF(SIDE, 16, W, 50), 1);
    text(L"Version " WINGLASS_VERSION, p.title.p, RectF(SIDE + 84, 18, W, 50), .55f);
    auto q = quit();
    dc->FillRoundedRectangle(RoundedRect(q, 8, 8), white(in(q, mx, my) ? .2f : .1f));
    text(L"Quit WinGlass", p.label.p, q, .9f);
    auto all = rows();
    int over = active >= 0 ? active : rowAt(my);
    std::wstring says = over >= 0 ? all[over].says : L"Point at a setting to see what it does";
    if (app.taken) says = std::wstring(SHORTCUTS[app.set.shortcut].name) + L" belongs to another program. Change it there, or choose another one here.";
    dc->FillRectangle(RectF(0, H - 42, W, H - 41), white(.1f));
    if (app.taken) b->SetColor(ColorF(1.f, .78f, .45f, k));
    else white(over >= 0 ? .92f : .5f);
    dc->DrawText(says.c_str(), (UINT32)says.size(), p.label.p, RectF(8, H - 40, W - 8, H - 4), b, D2D1_DRAW_TEXT_OPTIONS_CLIP);
    for (size_t i = 0; i < all.size() && i < knobs.size(); i++) {
        auto& r = all[i];
        float y = TOP + i * RH, c = y + RH / 2, right = W - SIDE, v = knobs[i].x;
        if (over == (int)i) dc->FillRoundedRectangle(RoundedRect(RectF(10, y + 2, W - 10, y + RH - 2), 9, 9), white(.06f));
        text(r.name, p.title.p, RectF(SIDE, y, right - 44, y + RH), .95f);
        if (r.value) {
            float l = right - TRACK, x = l + TRACK * std::clamp(v, 0.f, 1.f), s = active == (int)i ? 9.f : 7.5f;
            dc->FillRoundedRectangle(RoundedRect(RectF(l, c - 2, right, c + 2), 2, 2), white(.22f));
            dc->FillRoundedRectangle(RoundedRect(RectF(l, c - 2, x, c + 2), 2, 2), accent(1));
            dc->FillEllipse(Ellipse({x, c}, s, s), white(1));
        } else if (r.pick) {
            float l = right - SEG * 3;
            dc->FillRoundedRectangle(RoundedRect(RectF(l, c - 15, right, c + 15), 8, 8), white(.1f));
            dc->FillRoundedRectangle(RoundedRect(RectF(l + v * SEG + 2, c - 13, l + v * SEG + SEG - 2, c + 13), 7, 7), white(.24f));
            for (int n = 0; n < 3; n++) text(r.names[n], p.label.p, RectF(l + n * SEG, c - 15, l + n * SEG + SEG, c + 15), *r.pick == n ? 1.f : .7f);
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
    int i = rowAt(my);
    active = i >= 0 && rows()[i].value && mx > W - SIDE - TRACK - 12 ? i : -1;
    drag();
}
void SettingsPanel::drag() {
    if (active < 0) return;
    auto r = rows()[active];
    *r.value = r.lo + (r.hi - r.lo) * std::clamp((mx - (W - SIDE - TRACK)) / TRACK, 0.f, 1.f);
    if (r.value == &app.set.tint) app.style();
    dirty = true;
}
void SettingsPanel::release() {
    int i = rowAt(my), was = active;
    active = -1;
    dirty = true;
    if (was < 0) {
        if (in(quit(), mx, my)) return (void)PostMessageW(app.host, WM_CLOSE, 0, 0);
        if (i < 0) return;
        auto r = rows()[i];
        if (r.pick) {
            int n = (int)std::floor((mx - (W - SIDE - SEG * 3)) / SEG);
            if (n >= 0 && n < 3 && n != *r.pick) {
                *r.pick = n;
                if (r.pick == &app.set.shortcut) app.listen();
            }
        } else if (r.on) {
            *r.on = !*r.on;
            if (r.on == &app.set.wallpaper && *r.on) app.palette = wallpaperColours(app.wic.p);
        } else if (!r.value) {
            setAutostart(!autostart());
        }
        app.style();
    }
    app.set.save();
}
