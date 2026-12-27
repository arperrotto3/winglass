// Our own quick settings: Wi-Fi and Bluetooth, volume, brightness and where the sound goes.
#include "app.h"
#include "volume.h"
#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <highlevelmonitorconfigurationapi.h>
#include <mutex>
#include <physicalmonitorenumerationapi.h>
#include <thread>
#include <wlanapi.h>
using namespace D2D1;

namespace {
struct State {
    int wifi = -1, bluetooth = -1, light = -1;
    Nets nets;
    std::vector<BlueDevice> blue;
    bool looking = false;
    std::wstring busy, note;
};
// The machine that tests WinGlass has no radios. It gets made-up ones, so at least the lists are tried.
bool fake() {
    static bool f = GetEnvironmentVariableW(L"WINGLASS_TEST_RADIOS", nullptr, 0) != 0;
    return f;
}
std::mutex lock;
std::condition_variable wake;
std::deque<std::function<void()>> jobs;
State state;
std::atomic<int> lightTo{-1};

// Radios and monitors take their time to answer. They have a thread for that.
void later(std::function<void()> f) {
    static bool started;
    std::lock_guard<std::mutex> g(lock);
    jobs.push_back(std::move(f));
    wake.notify_one();
    if (started) return;
    started = true;
    std::thread([] {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        for (;;) {
            std::function<void()> job;
            {
                std::unique_lock<std::mutex> g(lock);
                wake.wait(g, [] { return !jobs.empty(); });
                job = std::move(jobs.front());
                jobs.pop_front();
            }
            job();
            PostMessageW(app.host, WM_QUICK, 0, 0);
        }
    }).detach();
}
// Through the cable, with the monitor itself. Many can do it, televisions mostly not.
template <class F> void eachScreen(HMONITOR m, F f) {
    DWORD n = 0;
    if (!GetNumberOfPhysicalMonitorsFromHMONITOR(m, &n) || !n) return;
    std::vector<PHYSICAL_MONITOR> all(n);
    if (!GetPhysicalMonitorsFromHMONITOR(m, n, all.data())) return;
    for (auto& p : all) f(p.hPhysicalMonitor);
    DestroyPhysicalMonitors(n, all.data());
}
void askAll(HMONITOR m) {
    State s;
    if (fake()) s.wifi = s.bluetooth = 1;
    else readRadios(s.wifi, s.bluetooth);
    eachScreen(m, [&](HANDLE h) {
        DWORD lo, now, hi;
        if (s.light < 0 && GetMonitorBrightness(h, &lo, &now, &hi) && hi > lo) s.light = (int)((now - lo) * 100 / (hi - lo));
    });
    std::lock_guard<std::mutex> g(lock);
    state.wifi = s.wifi, state.bluetooth = s.bluetooth, state.light = s.light;
}
void change(std::function<void(State&)> f) {
    {
        std::lock_guard<std::mutex> g(lock);
        f(state);
    }
    PostMessageW(app.host, WM_QUICK, 0, 0);
}
void look(int page, bool again) {
    if (page == 1) {
        Nets n;
        if (fake()) for (int i = 0; i < 9; i++) n.list.push_back({L"Network " + std::to_wstring(i + 1), i < 3 ? L"p" : L"", 95 - i * 10, DOT11_AUTH_ALGO_RSNA_PSK, i != 5, i == 0});
        else n = readNets(again);
        change([&](State& s) { s.nets = n, s.looking = false; });
    } else {
        std::vector<BlueDevice> b;
        if (fake()) b = {{L"Headphones", L"", 1, true, true}, {L"Controller", L"", 2, false, false}};
        else b = readBlue();
        change([&](State& s) { s.blue = b, s.looking = false; });
    }
}
void light(HMONITOR m, int v) {
    // While the slider moves only the newest value matters.
    if (lightTo.exchange(v) >= 0) return;
    later([m] {
        int v = lightTo.exchange(-1);
        if (v < 0) return;
        eachScreen(m, [&](HANDLE h) {
            DWORD lo, now, hi;
            if (GetMonitorBrightness(h, &lo, &now, &hi)) SetMonitorBrightness(h, lo + (hi - lo) * v / 100);
        });
    });
}
const float SIDE = 16, TILE = 52, ROW = 44, LINE = 34, FOOT = 40, TOPL = 58, ITEM = 46, FIELD = 88, MORE = 34;
const int SHOWN = 7;
}

void QuickPanel::toggle(Bar& from, float centre) {
    if (want) return close();
    app.closePanels(this);
    monitor = from.monitor;
    HMONITOR m = monitor;
    later([m] { askAll(m); });
    fresh = true;
    active = 0;
    W = 340;
    page = skip = 0;
    open_ = -1;
    forgetTyped();
    tall = 560; // room for what is only known in a moment
    update();
    open(from, centre);
}
void QuickPanel::update() {
    outs = soundOutputs();
    float level;
    bool quiet;
    hasSound = changeVolume(0, level, quiet);
    if (hasSound && active != 1) volume.to = level, muted = quiet;
    State s;
    {
        std::lock_guard<std::mutex> g(lock);
        s = state;
    }
    if (GetTickCount64() > radioHold) wifi = s.wifi, bluetooth = s.bluetooth;
    if (active != 2 && GetTickCount64() > lightHold) brightness = s.light, bright.to = std::max(0, s.light) / 100.f;
    if (fresh) volume.jump(volume.to), bright.jump(bright.to);
    nets = s.nets, blue = s.blue, looking = s.looking, busy = s.busy, note = s.note;
    if (page && open_ >= count()) open_ = -1;
    skip = std::clamp(skip, 0, std::max(0, count() - SHOWN));
    if (outs.size() > 6) outs.resize(6);
    yTiles = 14;
    yVolume = yTiles + (wifi >= 0 || bluetooth >= 0 ? TILE + 10 : 0);
    yLight = yVolume + (hasSound ? ROW : 0);
    yOuts = yLight + (brightness >= 0 ? ROW : 0) + (outs.empty() ? 0 : 28);
    float h = yOuts + outs.size() * LINE + FOOT + 6;
    if (page) h = TOPL + std::max(1, rowsShown()) * ITEM + (open_ >= 0 ? FIELD - ITEM : 0) + (note.empty() ? 0 : 30) + FOOT + 6;
    height.to = h;
    if (fresh) height.jump(h);
    fresh = false;
    H = height.x;
    dirty = true;
}
bool QuickPanel::moving(float dt) {
    wifiOn.to = wifi == 1, blueOn.to = bluetooth == 1;
    for (Spring* s : {&volume, &bright, &wifiOn, &blueOn, &height}) s->step(dt);
    H = height.x;
    return !height.rest() || !volume.rest() || !bright.rest() || !wifiOn.rest() || !blueOn.rest();
}
D2D1_RECT_F QuickPanel::tile(int i) const {
    bool both = wifi >= 0 && bluetooth >= 0;
    float w = both ? (W - SIDE * 2 - 10) / 2 : W - SIDE * 2, x = SIDE + (both && i ? w + 10 : 0);
    return RectF(x, yTiles, x + w, yTiles + TILE);
}
int QuickPanel::rowsShown() const { return std::min(SHOWN, count()); }
float QuickPanel::rowY(int i) const { return TOPL + (i - skip) * ITEM + (open_ >= skip && i > open_ ? FIELD - ITEM : 0); }
void QuickPanel::forgetTyped() {
    if (!typed.empty()) SecureZeroMemory(&typed[0], typed.size() * 2);
    typed.clear();
    showKey = false;
}
void QuickPanel::turn(int to) {
    page = to;
    skip = 0;
    open_ = -1;
    forgetTyped();
    if (to) {
        change([](State& s) { s.looking = true, s.note.clear(); });
        // First what is known already, then a fresh look around.
        later([to] { look(to, false); });
        if (to == 1) {
            change([](State& s) { s.looking = true; });
            later([] { look(1, true); });
        }
    }
    update();
}
void QuickPanel::pick(int i) {
    if (!busy.empty() || i < 0 || i >= count()) return;
    if (page == 2) {
        BlueDevice d = blue[i];
        change([&](State& s) { s.busy = d.name, s.note.clear(); });
        later([d] {
            std::wstring why = fake() ? L"" : linkBlue(d, !d.connected);
            change([&](State& s) { s.busy.clear(), s.note = why; });
            look(2, true);
        });
        return update();
    }
    Net n = nets.list[i];
    if (n.connected) {
        change([&](State& s) { s.busy = n.name, s.note.clear(); });
        later([] {
            if (!fake()) leaveNet(), Sleep(900);
            change([](State& s) { s.busy.clear(); });
            look(1, false);
        });
    } else if (!n.simple()) {
        close();
        return ::start(L"ms-availablenetworks:");
    } else if (n.secured && n.profile.empty()) {
        open_ = open_ == i ? -1 : i;
        forgetTyped();
    } else {
        open_ = i;
        join();
    }
    update();
}
void QuickPanel::join() {
    if (open_ < 0 || open_ >= (int)nets.list.size()) return;
    Net n = nets.list[open_];
    if (n.secured && n.profile.empty() && typed.size() < 8) {
        change([](State& s) { s.note = L"Wi-Fi passwords have at least 8 characters"; });
        return update();
    }
    std::wstring word = n.profile.empty() ? typed : L"";
    open_ = -1;
    forgetTyped();
    change([&](State& s) { s.busy = n.name, s.note.clear(); });
    later([n, word]() mutable {
        std::wstring why = fake() ? (Sleep(300), L"") : joinNet(n, word);
        if (!word.empty()) SecureZeroMemory(&word[0], word.size() * 2);
        change([&](State& s) { s.busy.clear(), s.note = why; });
        look(1, false);
    });
    update();
}
void QuickPanel::key(WPARAM k) {
    if (k == VK_ESCAPE) {
        if (open_ >= 0) open_ = -1, forgetTyped(), update();
        else if (page) turn(0);
        else close();
    }
    if (k == VK_RETURN && page == 1 && open_ >= 0) join();
}
void QuickPanel::type(wchar_t c) {
    if (page != 1 || open_ < 0) return;
    if (c == 8) {
        if (!typed.empty()) typed.back() = 0, typed.pop_back();
    } else if (c == 22 && OpenClipboard(hwnd)) {
        if (HANDLE h = GetClipboardData(CF_UNICODETEXT))
            if (auto* t = static_cast<const wchar_t*>(GlobalLock(h))) {
                for (; *t >= 32 && typed.size() < 63; t++) typed += *t;
                GlobalUnlock(h);
            }
        CloseClipboard();
    } else if (c >= 32 && typed.size() < 63) {
        typed += c;
    }
    dirty = true;
}
void QuickPanel::paintList(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* b, float k) {
    auto& p = app.paint;
    auto white = [&](float o) { b->SetColor(ColorF(1.f, 1.f, 1.f, o * k)); return b; };
    auto accent = [&](float o) { b->SetColor(ColorF(p.r.x, p.g.x, p.b.x, o * k)); return b; };
    auto text = [&](const std::wstring& t, IDWriteTextFormat* f, D2D1_RECT_F r, float o) { dc->DrawText(t.c_str(), (UINT32)t.size(), f, r, white(o), D2D1_DRAW_TEXT_OPTIONS_CLIP); };
    // Back, the title, and the switch.
    if (in(RectF(8, 10, 48, 48), mx, my)) dc->FillRoundedRectangle(RoundedRect(RectF(10, 12, 44, 46), 8, 8), white(.13f));
    dc->DrawLine({30, 22}, {23, 29}, white(.95f), 1.9f), dc->DrawLine({23, 29}, {30, 36}, white(.95f), 1.9f);
    text(page == 1 ? L"Wi-Fi" : L"Bluetooth", p.head.p, RectF(54, 12, W - 70, 46), 1);
    float on = std::clamp(page == 1 ? wifiOn.x : blueOn.x, 0.f, 1.f), right = W - SIDE;
    auto t = RoundedRect(RectF(right - 40, 19, right, 39), 10, 10);
    dc->FillRoundedRectangle(t, white(.18f)), dc->FillRoundedRectangle(t, accent(.85f * on));
    b->SetColor(ColorF(1 - .85f * on, 1 - .85f * on, 1 - .82f * on, k));
    dc->FillEllipse(Ellipse({right - 30 + 20 * on, 29}, 7, 7), b);

    int state_ = page == 1 ? wifi : bluetooth;
    if (!count()) {
        std::wstring s = state_ != 1 ? L"Turned off" : looking ? L"Looking\x2026" : page == 1 && nets.denied ? L"Windows needs Location to be on. Click here" : page == 1 ? L"No networks found" : L"No paired devices";
        text(s, p.label.p, RectF(0, TOPL, W, TOPL + ITEM), .75f);
    }
    for (int i = skip; i < std::min(count(), skip + SHOWN); i++) {
        float y = rowY(i), h = i == open_ ? FIELD : ITEM;
        auto r = RectF(SIDE - 6, y + 1, W - SIDE + 6, y + h - 2);
        bool linked = page == 1 ? nets.list[i].connected : blue[i].connected;
        const std::wstring& name = page == 1 ? nets.list[i].name : blue[i].name;
        bool now = name == busy, over = busy.empty() && in(r, mx, my);
        if (linked) dc->FillRoundedRectangle(RoundedRect(r, 9, 9), accent(.26f));
        if (over || i == open_) dc->FillRoundedRectangle(RoundedRect(r, 9, 9), white(.09f));
        float cx = r.left + 21, cy = y + ITEM / 2;
        if (page == 1) {
            int bars = nets.list[i].signal > 75 ? 4 : nets.list[i].signal > 50 ? 3 : nets.list[i].signal > 25 ? 2 : 1;
            for (int n = 0; n < 4; n++) dc->FillRoundedRectangle(RoundedRect(RectF(cx - 9 + n * 5, cy + 7 - (n + 1) * 3.8f, cx - 5.6f + n * 5, cy + 7), 1.2f, 1.2f), white(n < bars ? .95f : .25f));
        } else if (blue[i].sound) {
            dc->DrawLine({cx - 7, cy + 2}, {cx - 7, cy + 7}, white(.95f), 3.2f), dc->DrawLine({cx + 7, cy + 2}, {cx + 7, cy + 7}, white(.95f), 3.2f);
            for (int n = 0; n < 12; n++) {
                float a0 = 3.14159f * (1 + n / 12.f), a1 = 3.14159f * (1 + (n + 1) / 12.f);
                dc->DrawLine({cx + 7 * std::cos(a0), cy + 2 + 8 * std::sin(a0)}, {cx + 7 * std::cos(a1), cy + 2 + 8 * std::sin(a1)}, white(.95f), 1.8f);
            }
        } else {
            dc->DrawRoundedRectangle(RoundedRect(RectF(cx - 8, cy - 6, cx + 8, cy + 6), 5, 5), white(.95f), 1.7f);
            dc->FillEllipse(Ellipse({cx, cy}, 1.8f, 1.8f), white(.95f));
        }
        std::wstring s = now ? (linked ? L"Disconnecting\x2026" : L"Connecting\x2026") : linked ? (over ? L"Click to disconnect" : L"Connected") : page == 2 ? (over && blue[i].sound ? L"Click to connect" : L"Not connected") :
                         !nets.list[i].profile.empty() ? L"Saved" : nets.list[i].secured ? L"Secured" : L"Open, without a password";
        text(name, p.title.p, RectF(r.left + 44, y + 5, r.right - 10, y + 25), .97f);
        text(s, p.title.p, RectF(r.left + 44, y + 22, r.right - 10, y + 42), .6f);
        if (i != open_) continue;
        auto f = RoundedRect(RectF(r.left + 10, y + 48, r.right - 84, y + 80), 7, 7);
        dc->FillRoundedRectangle(f, white(.12f)), dc->DrawRoundedRectangle(f, white(.25f), 1);
        text(typed.empty() ? L"Password" : showKey ? typed : std::wstring(typed.size(), L'\x2022'), p.title.p, RectF(f.rect.left + 10, f.rect.top, f.rect.right - 44, f.rect.bottom), typed.empty() ? .5f : 1);
        if (!typed.empty()) text(showKey ? L"Hide" : L"Show", p.label.p, RectF(f.rect.right - 44, f.rect.top, f.rect.right, f.rect.bottom), .7f);
        auto c = RoundedRect(RectF(r.right - 78, y + 48, r.right - 10, y + 80), 7, 7);
        dc->FillRoundedRectangle(c, accent(.55f)), text(L"Join", p.label.p, c.rect, 1);
    }
    float y = H - FOOT;
    if (!note.empty()) b->SetColor(ColorF(1.f, .72f, .5f, k)), dc->DrawText(note.c_str(), (UINT32)note.size(), p.label.p, RectF(8, y - 32, W - 8, y - 2), b, D2D1_DRAW_TEXT_OPTIONS_CLIP);
    dc->FillRectangle(RectF(0, y, W, y + 1), white(.1f));
    text(looking && count() ? L"Looking for more\x2026" : count() > SHOWN ? L"Scroll for more \x00B7 Windows settings" : L"Windows settings", p.label.p, RectF(0, y, W, H), my >= y ? 1.f : .7f);
}
void QuickPanel::paint(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* b, float k) {
    if (page) return paintList(dc, b, k);
    auto& p = app.paint;
    auto white = [&](float o) { b->SetColor(ColorF(1.f, 1.f, 1.f, o * k)); return b; };
    auto accent = [&](float o) { b->SetColor(ColorF(p.r.x, p.g.x, p.b.x, o * k)); return b; };
    auto text = [&](const std::wstring& t, IDWriteTextFormat* f, D2D1_RECT_F r, float o) { dc->DrawText(t.c_str(), (UINT32)t.size(), f, r, white(o), D2D1_DRAW_TEXT_OPTIONS_CLIP); };
    for (int i = 0; i < 2; i++) {
        if ((i ? bluetooth : wifi) < 0) continue;
        auto r = tile(i);
        float on = i ? blueOn.x : wifiOn.x;
        dc->FillRoundedRectangle(RoundedRect(r, 10, 10), white(in(r, mx, my) ? .15f : .1f));
        dc->FillRoundedRectangle(RoundedRect(r, 10, 10), accent(.42f * on));
        float x = r.left + 26, y = (r.top + r.bottom) / 2;
        if (i) {
            // The rune, as five strokes.
            D2D1_POINT_2F q[] = {{x - 5, y - 5}, {x + 5, y + 5}, {x, y + 10}, {x, y - 10}, {x + 5, y - 5}, {x - 5, y + 5}};
            for (int n = 0; n < 5; n++) dc->DrawLine(q[n], q[n + 1], white(.95f), 1.7f);
        } else {
            for (int n = 0; n < 3; n++) {
                Com<ID2D1PathGeometry> g;
                Com<ID2D1GeometrySink> s;
                float a = 5.f + n * 4.5f, d = a * .72f;
                if (FAILED(app.gfx.d2d->CreatePathGeometry(g.put())) || FAILED(g->Open(s.put()))) continue;
                s->BeginFigure({x - d, y + 7 - d}, D2D1_FIGURE_BEGIN_HOLLOW);
                s->AddArc(ArcSegment({x + d, y + 7 - d}, {a, a}, 0, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
                s->EndFigure(D2D1_FIGURE_END_OPEN);
                s->Close();
                dc->DrawGeometry(g.p, white(.95f), 1.9f);
            }
            dc->FillEllipse(Ellipse({x, y + 7}, 1.9f, 1.9f), white(.95f));
        }
        // The arrow at the end opens the list.
        if (in(RectF(r.right - MORE, r.top, r.right, r.bottom), mx, my)) dc->FillRoundedRectangle(RoundedRect(RectF(r.right - MORE + 2, r.top + 4, r.right - 4, r.bottom - 4), 7, 7), white(.16f));
        dc->FillRectangle(RectF(r.right - MORE, r.top + 12, r.right - MORE + 1, r.bottom - 12), white(.2f));
        dc->DrawLine({r.right - 19, y - 5}, {r.right - 14, y}, white(.9f), 1.7f), dc->DrawLine({r.right - 14, y}, {r.right - 19, y + 5}, white(.9f), 1.7f);
        text(i ? L"Bluetooth" : L"Wi-Fi", p.title.p, RectF(x + 22, r.top + 7, r.right - MORE, r.top + 27), .97f);
        text((i ? bluetooth : wifi) == 1 ? L"On" : L"Off", p.title.p, RectF(x + 22, r.top + 25, r.right - MORE, r.top + 45), .65f);
    }
    auto slider = [&](float y, float v, bool dim) {
        float l = SIDE + 38, r = W - SIDE - 44, c = y + ROW / 2, x = l + (r - l) * std::clamp(v, 0.f, 1.f);
        dc->FillRoundedRectangle(RoundedRect(RectF(l, c - 3, r, c + 3), 3, 3), white(.2f));
        dc->FillRoundedRectangle(RoundedRect(RectF(l, c - 3, x, c + 3), 3, 3), dim ? white(.4f) : accent(1));
        dc->FillEllipse(Ellipse({x, c}, 8, 8), white(1));
        text(std::to_wstring((int)std::lround(std::clamp(v, 0.f, 1.f) * 100)), p.label.p, RectF(r + 8, y, W - 8, y + ROW), .8f);
    };
    if (hasSound) {
        slider(yVolume, volume.x, muted);
        float x = SIDE + 12, c = yVolume + ROW / 2;
        dc->FillRectangle(RectF(x - 7, c - 3, x - 3, c + 3), white(.95f));
        for (int n = 0; n < 6; n++) dc->DrawLine({x - 3.f + n, c - 3.f - n}, {x - 3.f + n, c + 3.f + n}, white(.95f), 1.2f);
        if (muted) dc->DrawLine({x + 6, c - 4}, {x + 13, c + 4}, white(.95f), 1.7f), dc->DrawLine({x + 6, c + 4}, {x + 13, c - 4}, white(.95f), 1.7f);
        else dc->DrawLine({x + 7, c - 3}, {x + 7, c + 3}, white(.95f), 1.7f), dc->DrawLine({x + 11, c - 6}, {x + 11, c + 6}, white(volume.to > .5f ? .95f : .35f), 1.7f);
    }
    if (brightness >= 0) {
        slider(yLight, bright.x, false);
        float x = SIDE + 12, c = yLight + ROW / 2;
        dc->DrawEllipse(Ellipse({x, c}, 4, 4), white(.95f), 1.7f);
        for (int n = 0; n < 8; n++) {
            float s = std::sin(n * .7854f), q = std::cos(n * .7854f);
            dc->DrawLine({x + q * 7, c + s * 7}, {x + q * 9.5f, c + s * 9.5f}, white(.95f), 1.7f);
        }
    }
    if (!outs.empty()) text(L"Sound output", p.title.p, RectF(SIDE + 4, yOuts - 26, W, yOuts - 2), .6f);
    for (size_t i = 0; i < outs.size(); i++) {
        auto r = RectF(SIDE - 6, yOuts + i * LINE, W - SIDE + 6, yOuts + (i + 1) * LINE - 2);
        if (outs[i].current) dc->FillRoundedRectangle(RoundedRect(r, 7, 7), accent(.26f));
        else if (in(r, mx, my)) dc->FillRoundedRectangle(RoundedRect(r, 7, 7), white(.1f));
        text(outs[i].name, p.title.p, RectF(r.left + 12, r.top, r.right - 10, r.bottom), outs[i].current ? 1.f : .85f);
    }
    auto f = RectF(0, H - FOOT, W, H);
    dc->FillRectangle(RectF(0, H - FOOT, W, H - FOOT + 1), white(.1f));
    text(L"Networks, devices and more", p.label.p, f, in(f, mx, my) ? 1.f : .7f);
}
void QuickPanel::press() {
    active = 0;
    if (!page && mx > SIDE + 28 && mx < W - SIDE - 34) {
        if (hasSound && my >= yVolume && my < yVolume + ROW) active = 1;
        if (brightness >= 0 && my >= yLight && my < yLight + ROW) active = 2;
    }
    drag();
}
void QuickPanel::drag() {
    if (!active) return;
    float v = std::clamp((mx - SIDE - 38) / (W - SIDE * 2 - 82), 0.f, 1.f);
    if (active == 1) {
        setVolume(v);
        muted = false;
        volume.to = v;
    } else {
        light(monitor, (int)std::lround(v * 100));
        lightHold = GetTickCount64() + 1500;
        bright.to = v;
    }
}
void QuickPanel::release() {
    if (active) {
        active = 0;
        return;
    }
    auto flip = [&](int i) {
        int& v = i ? bluetooth : wifi;
        v = !v;
        bool on = v, blue_ = i;
        radioHold = GetTickCount64() + 2500; // it takes a moment until the radio says so itself
        HMONITOR m = monitor;
        int p = page;
        later([=] { if (!fake()) switchRadio(blue_, on); });
        later([=] { askAll(m); if (p) Sleep(on ? 1500 : 0), look(p, on); });
        dirty = true;
    };
    if (page) {
        if (my < TOPL - 6) {
            if (mx < 60) return turn(0);
            if (mx > W - SIDE - 50) flip(page - 1);
            return;
        }
        if (my >= H - FOOT) {
            ::start(page == 1 ? L"ms-settings:network-wifi" : L"ms-settings:bluetooth");
            return close();
        }
        if (!count() && page == 1 && nets.denied && my < TOPL + ITEM) {
            ::start(L"ms-settings:privacy-location");
            return close();
        }
        for (int i = skip; i < std::min(count(), skip + SHOWN); i++) {
            float y = rowY(i);
            if (my < y || my >= y + (i == open_ ? FIELD : ITEM)) continue;
            if (i == open_ && my >= y + ITEM) {
                if (mx > W - SIDE - 74) join();
                else if (mx > W - SIDE - 126) showKey = !showKey, dirty = true;
                return;
            }
            return pick(i);
        }
        return;
    }
    if (my >= H - FOOT) {
        close();
        return sendKey('A');
    }
    for (int i = 0; i < 2; i++) {
        if ((i ? bluetooth : wifi) < 0 || !in(tile(i), mx, my)) continue;
        return mx >= tile(i).right - MORE ? turn(i + 1) : flip(i);
    }
    if (hasSound && mx < SIDE + 28 && my >= yVolume && my < yVolume + ROW) toggleMute();
    for (size_t i = 0; i < outs.size(); i++) if (my >= yOuts + i * LINE && my < yOuts + (i + 1) * LINE) setSoundOutput(outs[i].id);
    update();
}
void QuickPanel::wheel(float n) {
    if (page) {
        if (open_ < 0) skip = std::clamp(skip - (int)std::lround(n), 0, std::max(0, count() - SHOWN));
        return;
    }
    app.scroll((int)n);
    update();
}
