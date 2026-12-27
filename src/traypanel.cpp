// The pop-up with all icons of the notification area.
#include "app.h"
#include <algorithm>
using namespace D2D1;

static const int COLS = 6;
static const float C = 46, EDGE = 12, FOOT = 30;

void TrayPanel::toggle(Bar& from, float centre) {
    if (want) return close();
    app.closePanels(this);
    update();
    int n = std::max(1, (int)icons.size());
    W = std::max(236.f, std::min(n, COLS) * C + EDGE * 2);
    H = (n + COLS - 1) / COLS * C + EDGE + FOOT;
    pressed = -1;
    menuOf = 0;
    open(from, centre);
}
void TrayPanel::update() {
    auto was = std::move(icons);
    auto old = std::move(bitmaps);
    icons = app.icons;
    bitmaps.assign(icons.size(), {});
    for (size_t i = 0; i < icons.size(); i++)
        for (size_t n = 0; n < was.size() && n < old.size(); n++) if (was[n].serial == icons[i].serial) bitmaps[i] = old[n];
    dirty = true;
}
int TrayPanel::at(float x, float y) const {
    int c = (int)std::floor((x - EDGE) / C), r = (int)std::floor((y - EDGE / 2) / C), i = r * COLS + c;
    return c >= 0 && c < COLS && r >= 0 && i < (int)icons.size() ? i : -1;
}
void TrayPanel::paint(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* b, float k) {
    auto white = [&](float o) { b->SetColor(ColorF(1.f, 1.f, 1.f, o * k)); return b; };
    int over = at(mx, my);
    for (int i = 0; i < (int)icons.size(); i++) {
        float x = EDGE + i % COLS * C + C / 2, y = EDGE / 2 + i / COLS * C + C / 2, s = pressed == i ? 9.f : over == i ? 12.f : 11.f;
        bool kept = std::find(app.kept.begin(), app.kept.end(), icons[i].key) != app.kept.end();
        if (i == over) dc->FillRoundedRectangle(RoundedRect(RectF(x - 20, y - 20, x + 20, y + 20), 8, 8), white(.15f));
        if (!bitmaps[i] && icons[i].icon) dc->CreateBitmapFromWicBitmap(icons[i].icon.p, nullptr, bitmaps[i].put());
        if (bitmaps[i]) dc->DrawBitmap(bitmaps[i].p, RectF(x - s, y - s, x + s, y + s), k, D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC);
        if (kept) b->SetColor(ColorF(app.paint.r.x, app.paint.g.x, app.paint.b.x, k)), dc->FillEllipse(Ellipse({x + 14, y - 14}, 2.5f, 2.5f), b);
    }
    std::wstring t = icons.empty() ? L"No tray icons yet" : over >= 0 && !icons[over].tip.empty() ? icons[over].tip : L"Middle-click keeps one on the bar";
    for (auto& c : t) if (c == L'\n' || c == L'\r') c = L' ';
    dc->DrawText(t.c_str(), (UINT32)t.size(), app.paint.title.p, RectF(EDGE + 4, H - FOOT, W - EDGE, H - 4), white(over >= 0 ? .95f : .55f), D2D1_DRAW_TEXT_OPTIONS_CLIP);
}
void TrayPanel::release() {
    int i = at(mx, my), was = pressed;
    pressed = -1;
    dirty = true;
    if (i < 0 || i != was) return;
    bool twice = clickedKey == icons[i].key && GetTickCount64() - clicked < GetDoubleClickTime();
    clicked = GetTickCount64();
    clickedKey = twice ? L"" : icons[i].key;
    // It stays open; it closes by itself when the program comes to the front.
    clickTray(icons[i], twice ? TrayClick::Double : TrayClick::Left);
}
void TrayPanel::other() {
    int i = at(mx, my);
    if (i < 0) return;
    // Its menu takes the keyboard. The pop-up stays until something is clicked that is neither of them.
    GetWindowThreadProcessId(icons[i].window, &menuOf);
    SetTimer(app.host, HOLD, 60, nullptr);
    clickTray(icons[i], TrayClick::Right);
}
void TrayPanel::watch() {
    auto end = [&](bool shut) {
        KillTimer(app.host, HOLD);
        menuOf = 0;
        if (shut) close();
    };
    if (!want) return end(false);
    DWORD front = 0, under = 0;
    POINT p;
    GetCursorPos(&p);
    HWND at_ = WindowFromPoint(p);
    GetWindowThreadProcessId(GetForegroundWindow(), &front);
    GetWindowThreadProcessId(at_, &under);
    bool pressed_ = (GetAsyncKeyState(VK_LBUTTON) | GetAsyncKeyState(VK_RBUTTON)) & 0x8001;
    if (pressed_ && at_ != hwnd && under != menuOf) return end(true);
    if (GetForegroundWindow() == hwnd) return; // the menu is closed, and it is our turn again
    if (front && front != menuOf && front != GetCurrentProcessId()) end(true);
}
void TrayPanel::middle() {
    int i = at(mx, my);
    if (i >= 0) app.keepTray(icons[i].key);
    dirty = true;
}
