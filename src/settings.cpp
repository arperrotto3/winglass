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
    const wchar_t* says = L""; // what it does, shown below while the pointer is on it
};
std::vector<Row> rows() {
    auto& s = app.set;
    return {
        {L"Glass", nullptr, 0, 1, nullptr, 1, L"How the blur behind the bar looks"},
        {L"Tint", &s.tint, 0, 1, nullptr, 0, L"How much color covers the glass"},
        {L"Size", &s.size, .8f, 1.4f, nullptr, 0, L"The size of the whole bar"},
        {L"Bounce", &s.bounce, 0, 1, nullptr, 0, L"How far icons spring up when you point at them"},
        {L"Hover zoom", &s.magnify, 0, .5f, nullptr, 0, L"How much icons grow when you point at them. All the way left: not at all"},
        {L"Colors from wallpaper", nullptr, 0, 1, &s.wallpaper, 0, L"Glass and highlights take the colors of your wallpaper"},
        {L"PC stats", nullptr, 0, 1, &s.stats, 0, L"Processor, memory, graphics card and its temperature on the bar"},
        {L"Claude usage", nullptr, 0, 1, &s.claude, 0, L"Your Claude limits, from the Claude desktop app"},
        {L"Apps button", nullptr, 0, 1, &s.appsButton, 0, L"The magnifying glass next to Start"},
        {L"Tray icons", nullptr, 0, 1, &s.tray, 0, L"The arrow with the icons of background apps"},
        {L"Bar on every screen", nullptr, 0, 1, &s.allScreens, 0, L"Off: only on your main screen"},
        {L"WinGlass Start menu", nullptr, 0, 1, &s.ownStart, 0, L"What the Start button opens. Off: the Start menu of Windows"},
        {L"WinGlass quick settings", nullptr, 0, 1, &s.ownQuick, 0, L"What the sliders button opens. Off: the quick settings of Windows"},
        {L"WinGlass Alt+Tab", nullptr, 0, 1, &s.altTab, 0, L"Off: the Alt+Tab of Windows"},
        {L"Windows key opens WinGlass Start", nullptr, 0, 1, &s.winKey, 0, L"The Windows key opens the WinGlass Start menu instead of the one of Windows"},
        {L"Hide the Windows taskbar", nullptr, 0, 1, &s.replace, 0, L"WinGlass takes its place. It comes back when you quit"},
        {L"Start with Windows", nullptr, 0, 1, nullptr, 2, L"WinGlass starts when you sign in"},
        {L"Look for updates", nullptr, 0, 1, &s.updates, 0, L"Once a day, on GitHub. Nothing is installed without a click"},
    };
}
const float RH = 36, TOP = 58, SIDE = 20, TRACK = 190, WIDE = 600;
const int FULL = 5; // so many rows go all the way across; the switches stand in two columns
D2D1_RECT_F spot(int i) {
    if (i < FULL) return RectF(0, TOP + i * RH, WIDE, TOP + (i + 1) * RH);
    int n = i - FULL, row = n / 2;
    float x = n % 2 * (WIDE / 2), y = TOP + (FULL + row) * RH + 8;
    return RectF(x, y, x + WIDE / 2, y + RH);
}
int spotAt(float x, float y, int n) {
    for (int i = 0; i < n; i++) {
        auto r = spot(i);
        if (x >= r.left && x < r.right && y >= r.top && y < r.bottom) return i;
    }
    return -1;
}
D2D1_RECT_F updateButton() { return RectF(WIDE - SIDE - 260, 16, WIDE - SIDE, 44); }
}

void SettingsPanel::toggle(Bar& from, float centre) {
    if (want) return close();
    app.closePanels(this);
    W = WIDE;
    H = spot((int)rows().size() - 1).bottom + 44;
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
    auto u = updateState();
    std::wstring t = u.state == Update::Looking ? L"Looking for updates\x2026" : u.state == Update::Ready ? L"Update to " + u.version : u.state == Update::Fetching ? L"Updating\x2026" : u.state == Update::Failed ? u.why :
                     L"Version " WINGLASS_VERSION + std::wstring(u.state == Update::Newest ? L" \x00B7 up to date" : L" \x00B7 check for updates");
    auto ub = updateButton();
    if (u.state == Update::Ready) dc->FillRoundedRectangle(RoundedRect(ub, 8, 8), accent(.45f));
    else if (in(ub, mx, my)) dc->FillRoundedRectangle(RoundedRect(ub, 8, 8), white(.12f));
    dc->DrawText(t.c_str(), (UINT32)t.size(), p.label.p, ub, white(.85f), D2D1_DRAW_TEXT_OPTIONS_CLIP);
    auto all = rows();
    int over = active >= 0 ? active : spotAt(mx, my, (int)all.size());
    std::wstring says = !hint.empty() ? hint : over >= 0 ? all[over].says : L"Point at a setting to see what it does";
    dc->FillRectangle(RectF(0, H - 38, W, H - 37), white(.1f));
    dc->DrawText(says.c_str(), (UINT32)says.size(), p.label.p, RectF(8, H - 36, W - 8, H - 4), white(over >= 0 || !hint.empty() ? .92f : .5f), D2D1_DRAW_TEXT_OPTIONS_CLIP);
    for (size_t i = 0; i < all.size() && i < knobs.size(); i++) {
        auto& r = all[i];
        auto s = spot((int)i);
        float y = s.top, c = y + RH / 2, right = s.right - SIDE, v = knobs[i].x;
        if (over == (int)i && active < 0) dc->FillRoundedRectangle(RoundedRect(RectF(s.left + 8, y + 1, s.right - 8, y + RH - 1), 7, 7), white(.06f));
        dc->DrawText(r.name, lstrlenW(r.name), p.title.p, RectF(s.left + SIDE, y, right - 44, y + RH), white(.95f));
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
    int i = spotAt(mx, my, (int)all.size());
    active = i >= 0 && i < (int)all.size() && all[i].value && mx > W - SIDE - TRACK - 12 ? i : -1;
    if (active >= 0) drag();
}
void SettingsPanel::drag() {
    if (active < 0) return;
    hint.clear();
    auto r = rows()[active];
    *r.value = r.lo + (r.hi - r.lo) * std::clamp((mx - (W - SIDE - TRACK)) / TRACK, 0.f, 1.f);
    if (r.value == &app.set.size) app.size.to = app.set.size, app.dirty = true;
    else app.apply();
    dirty = true;
}
void SettingsPanel::release() {
    auto all = rows();
    int i = spotAt(mx, my, (int)all.size()), was = active;
    active = -1;
    dirty = true;
    if (was < 0 && in(updateButton(), mx, my)) {
        if (updateState().state == Update::Ready) fetchUpdate(app.host, WM_UPDATE);
        else lookForUpdate(app.host, WM_UPDATE);
        return;
    }
    if (was >= 0) {
        // The strip Windows keeps free follows once, at the end.
        if (all[was].value == &app.set.size) app.dockAgain = true;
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
            // The Windows key can only open our menu if there is one. The two switches move together.
            auto& s = app.set;
            if (r.on == &s.ownStart) {
                if (!s.ownStart) s.winKey = false;
                hint = s.ownStart ? L"The Start button now opens the WinGlass Start menu" : L"The Start button now opens the Start menu of Windows. Try it";
            }
            if (r.on == &s.winKey) {
                if (s.winKey) s.ownStart = true;
                hint = s.winKey ? L"Press the Windows key to try it" : L"The Windows key opens the Start menu of Windows again";
            }
            if (r.on == &app.set.allScreens) app.rebuild = true;
        }
    }
    app.apply();
    app.set.save();
}
void SettingsPanel::moved() {
    int i = spotAt(mx, my, (int)rows().size());
    if (i != hintAt) hint.clear();
    hintAt = i;
}
