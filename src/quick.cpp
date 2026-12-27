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
using namespace D2D1;

bool readRadios(int& wifi, int& bluetooth); // -1: there is none
void switchRadio(bool bluetooth, bool on);

namespace {
struct State { int wifi = -1, bluetooth = -1, light = -1; };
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
    readRadios(s.wifi, s.bluetooth);
    eachScreen(m, [&](HANDLE h) {
        DWORD lo, now, hi;
        if (s.light < 0 && GetMonitorBrightness(h, &lo, &now, &hi) && hi > lo) s.light = (int)((now - lo) * 100 / (hi - lo));
    });
    std::lock_guard<std::mutex> g(lock);
    state = s;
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
const float SIDE = 16, TILE = 52, ROW = 44, LINE = 34, FOOT = 40;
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
    tall = 520; // room for what is only known in a moment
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
    fresh = false;
    if (outs.size() > 6) outs.resize(6);
    yTiles = 14;
    yVolume = yTiles + (wifi >= 0 || bluetooth >= 0 ? TILE + 10 : 0);
    yLight = yVolume + (hasSound ? ROW : 0);
    yOuts = yLight + (brightness >= 0 ? ROW : 0) + (outs.empty() ? 0 : 28);
    H = yOuts + outs.size() * LINE + FOOT + 6;
    dirty = true;
}
bool QuickPanel::moving(float dt) {
    wifiOn.to = wifi == 1, blueOn.to = bluetooth == 1;
    for (Spring* s : {&volume, &bright, &wifiOn, &blueOn}) s->step(dt);
    return !volume.rest() || !bright.rest() || !wifiOn.rest() || !blueOn.rest();
}
D2D1_RECT_F QuickPanel::tile(int i) const {
    bool both = wifi >= 0 && bluetooth >= 0;
    float w = both ? (W - SIDE * 2 - 10) / 2 : W - SIDE * 2, x = SIDE + (both && i ? w + 10 : 0);
    return RectF(x, yTiles, x + w, yTiles + TILE);
}
void QuickPanel::paint(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* b, float k) {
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
        text(i ? L"Bluetooth" : L"Wi-Fi", p.title.p, RectF(x + 22, r.top + 7, r.right - 4, r.top + 27), .97f);
        text((i ? bluetooth : wifi) == 1 ? L"On" : L"Off", p.title.p, RectF(x + 22, r.top + 25, r.right - 4, r.top + 45), .65f);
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
    if (mx > SIDE + 28 && mx < W - SIDE - 34) {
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
    if (my >= H - FOOT) {
        close();
        return sendKey('A');
    }
    for (int i = 0; i < 2; i++) {
        int& v = i ? bluetooth : wifi;
        if (v < 0 || !in(tile(i), mx, my)) continue;
        v = !v;
        bool on = v, blue = i;
        radioHold = GetTickCount64() + 2500; // it takes a moment until the radio says so itself
        HMONITOR m = monitor;
        later([=] { switchRadio(blue, on); });
        later([=] { askAll(m); });
        return;
    }
    if (hasSound && mx < SIDE + 28 && my >= yVolume && my < yVolume + ROW) toggleMute();
    for (size_t i = 0; i < outs.size(); i++) if (my >= yOuts + i * LINE && my < yOuts + (i + 1) * LINE) setSoundOutput(outs[i].id);
    update();
}
void QuickPanel::wheel(float n) {
    app.scroll((int)n);
    update();
}
