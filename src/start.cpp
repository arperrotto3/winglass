// The Start menu: every installed program, a search, and the power buttons.
#include "app.h"
#include <algorithm>
#include <mutex>
#include <powrprof.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <thread>
using namespace D2D1;

static const PROPERTYKEY TARGET = {{0xB9B4B3FC, 0x2B51, 0x4A42, {0xB5, 0xD8, 0x32, 0x41, 0x46, 0xAF, 0xCF, 0x25}}, 2};
static const GUID ENUM_ITEMS = {0x94f60519, 0x2850, 0x4924, {0xaa, 0x5a, 0xd1, 0x5e, 0x84, 0x86, 0x80, 0x39}};
static const int COLS = 6;
static const float CW = 96, CH = 88, TOP = 74, FOOT = 50, SIDE = 18;
static const wchar_t* POWER[] = {L"Settings", L"Lock", L"Sleep", L"Restart", L"Shut down"};

static std::mutex lock;
static std::vector<std::shared_ptr<StartItem>> found;
static bool busy;

static std::wstring take_(wchar_t* p) {
    std::wstring s = p ? p : L"";
    CoTaskMemFree(p);
    return s;
}
void StartMenu::scan() {
    {
        std::lock_guard<std::mutex> g(lock);
        if (busy) return;
        busy = true;
    }
    std::vector<std::shared_ptr<StartItem>> old = all;
    std::thread([old] {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
        if (SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) {
            std::vector<std::shared_ptr<StartItem>> list;
            Com<IShellItem> folder;
            Com<IEnumShellItems> e;
            if (SUCCEEDED(SHCreateItemFromParsingName(L"shell:AppsFolder", nullptr, __uuidof(IShellItem), folder.pv())) &&
                SUCCEEDED(folder->BindToHandler(nullptr, ENUM_ITEMS, __uuidof(IEnumShellItems), e.pv()))) {
                Com<IShellItem> i;
                while (e->Next(1, i.put(), nullptr) == S_OK) {
                    auto n = std::make_shared<StartItem>();
                    wchar_t* t = nullptr;
                    if (SUCCEEDED(i->GetDisplayName(SIGDN_NORMALDISPLAY, &t))) n->name = take_(t);
                    if (SUCCEEDED(i->GetDisplayName(SIGDN_PARENTRELATIVEPARSING, &t))) n->id = take_(t);
                    if (n->name.empty() || n->id.empty()) continue;
                    std::wstring target;
                    Com<IShellItem2> two;
                    if (SUCCEEDED(i->QueryInterface(__uuidof(IShellItem2), two.pv())) && SUCCEEDED(two->GetString(TARGET, &t))) target = lower(take_(t));
                    // Manuals, web pages and uninstallers are not programs.
                    size_t dot = target.find_last_of(L'.');
                    std::wstring ext = dot == std::wstring::npos ? L"" : target.substr(dot);
                    if (!target.empty() && ext != L".exe" && ext != L".msc") continue;
                    if (lower(n->name).find(L"uninstall") != std::wstring::npos) continue;
                    n->launch = L"shell:AppsFolder\\" + n->id;
                    n->id = lower(n->id);
                    n->key = target.empty() ? n->id : target;
                    n->used = GetPrivateProfileIntW(L"used", n->id.c_str(), 0, dataFile(L"winglass.ini").c_str());
                    for (auto& o : old) if (o->id == n->id) n->icon = o->icon;
                    list.push_back(n);
                }
            }
            {
                std::lock_guard<std::mutex> g(lock);
                found = list;
            }
            PostMessageW(app.host, WM_FOUND, 1, 0);
            Com<IWICImagingFactory> wic;
            CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, __uuidof(IWICImagingFactory), wic.pv());
            int done = 0;
            for (auto& n : list) {
                if (!wic || n->icon) continue;
                Com<IWICBitmap> b = loadIcon(wic.p, n->launch, 72);
                {
                    std::lock_guard<std::mutex> g(lock);
                    n->icon = b;
                }
                if (++done % 12 == 0) PostMessageW(app.host, WM_FOUND, 0, 0);
            }
            PostMessageW(app.host, WM_FOUND, 0, 0);
            wic.reset();
            folder.reset();
            e.reset();
            CoUninitialize();
        }
        std::lock_guard<std::mutex> g(lock);
        busy = false;
    }).detach();
}
void StartMenu::take() {
    {
        std::lock_guard<std::mutex> g(lock);
        all = found;
    }
    std::sort(all.begin(), all.end(), [](auto& a, auto& b) {
        return a->used != b->used ? a->used > b->used : CompareStringEx(LOCALE_NAME_USER_DEFAULT, NORM_IGNORECASE, a->name.c_str(), -1, b->name.c_str(), -1, nullptr, nullptr, 0) == CSTR_LESS_THAN;
    });
    filter();
}
// 0 for no match; the better the match, the higher.
static int fits(const std::wstring& name, const std::wstring& q) {
    size_t at = name.find(q);
    if (at == 0) return 3;
    if (name.find(L" " + q) != std::wstring::npos) return 2;
    if (at != std::wstring::npos) return 1;
    // First letters: "vsc" finds Visual Studio Code.
    std::wstring first;
    for (size_t i = 0; i < name.size(); i++) if (name[i] != L' ' && (!i || name[i - 1] == L' ')) first += name[i];
    return first.find(q) == 0 ? 2 : 0;
}
void StartMenu::filter() {
    std::wstring q = lower(query);
    while (!q.empty() && q.back() == L' ') q.pop_back();
    shown.clear();
    for (auto& i : all) if (q.empty() || fits(lower(i->name), q)) shown.push_back(i);
    if (!q.empty()) std::stable_sort(shown.begin(), shown.end(), [&](auto& a, auto& b) { return fits(lower(a->name), q) > fits(lower(b->name), q); });
    selected = std::clamp(selected, 0, std::max(0, (int)shown.size() - 1));
    dirty = true;
}
void StartMenu::toggle(Bar& from) {
    if (want) return close();
    app.settings.close();
    query.clear();
    selected = 0;
    sure = -1;
    scroll.jump(0);
    selX.jump(0), selY.jump(0);
    filter();
    W = COLS * CW + SIDE * 2;
    H = TOP + CH * 5 + FOOT + 6;
    open(from, from.centreOf(W / 2 - 4));
    static ULONGLONG scanned;
    if (GetTickCount64() - scanned > 60000) scanned = GetTickCount64(), scan(); // something may have been installed
}
D2D1_RECT_F StartMenu::cell(int i) const {
    float x = SIDE + i % COLS * CW, y = TOP + i / COLS * CH - scroll.x;
    return RectF(x, y, x + CW, y + CH);
}
D2D1_RECT_F StartMenu::power(int i) const {
    float w = 84, x = i ? W - SIDE - (5 - i) * w : SIDE;
    return RectF(x, H - FOOT + 9, x + w - 4, H - 11);
}
float StartMenu::most() const { return std::max(0.f, ((int)shown.size() + COLS - 1) / COLS * CH - (H - TOP - FOOT)); }
int StartMenu::at(float x, float y) const {
    if (y < TOP || y > H - FOOT) return -1;
    for (int i = 0; i < (int)shown.size(); i++) if (in(cell(i), x, y)) return i;
    return -1;
}
void StartMenu::show(int i) {
    if (shown.empty()) return;
    selected = std::clamp(i, 0, (int)shown.size() - 1);
    float y = selected / COLS * CH, room = H - TOP - FOOT;
    scroll.to = std::clamp(scroll.to, y + CH - room, y);
    scroll.to = std::clamp(scroll.to, 0.f, most());
}
void StartMenu::run(int i) {
    if (i >= 0 && i < (int)shown.size()) {
        auto& n = *shown[i];
        n.used++;
        WritePrivateProfileStringW(L"used", n.id.c_str(), std::to_wstring(n.used).c_str(), dataFile(L"winglass.ini").c_str());
        ::start(n.launch);
        for (auto& b : app.bars) for (auto& a : b->scene.apps) if (a.key == n.key || a.id == n.id) a.hop.v = 190, b->dirty = true;
        close();
    } else if (shown.empty() && !query.empty()) {
        std::wstring q;
        char u[1024];
        int n = WideCharToMultiByte(CP_UTF8, 0, query.c_str(), (int)query.size(), u, sizeof u, nullptr, nullptr);
        const wchar_t* hex = L"0123456789ABCDEF";
        for (int c = 0; c < n; c++) {
            BYTE v = (BYTE)u[c];
            if (v < 128 && isalnum(v)) q += (wchar_t)v;
            else q += L'%', q += hex[v >> 4], q += hex[v & 15];
        }
        ::start(L"https://www.google.com/search?q=" + q);
        close();
    }
}
bool StartMenu::moving(float dt) {
    if (!shown.empty()) selX.to = (float)(selected % COLS), selY.to = (float)(selected / COLS);
    scroll.step(dt), selX.step(dt), selY.step(dt);
    return !scroll.rest() || !selX.rest() || !selY.rest();
}
void StartMenu::paint(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* b, float k) {
    auto& p = app.paint;
    auto white = [&](float o) { b->SetColor(ColorF(1.f, 1.f, 1.f, o * k)); return b; };
    auto text = [&](const std::wstring& t, IDWriteTextFormat* f, D2D1_RECT_F r, float o) { dc->DrawText(t.c_str(), (UINT32)t.size(), f, r, white(o), D2D1_DRAW_TEXT_OPTIONS_CLIP); };
    // The search field.
    auto f = RoundedRect(RectF(SIDE, 16, W - SIDE, 56), 9, 9);
    dc->FillRoundedRectangle(f, white(.1f));
    dc->DrawRoundedRectangle(f, white(.16f), 1);
    dc->DrawEllipse(Ellipse({SIDE + 20, 34}, 5.5f, 5.5f), white(.7f), 1.6f);
    dc->DrawLine({SIDE + 24, 38}, {SIDE + 28, 42}, white(.7f), 1.6f);
    auto tr = RectF(SIDE + 40, 16, W - SIDE - 12, 56);
    text(query.empty() ? L"Search your apps" : query, p.title.p, tr, query.empty() ? .5f : 1);
    Com<IDWriteTextLayout> l;
    DWRITE_TEXT_METRICS m{};
    if (SUCCEEDED(p.write->CreateTextLayout(query.c_str(), (UINT32)query.size(), p.title.p, 500, 40, l.put()))) l->GetMetrics(&m);
    dc->FillRectangle(RectF(tr.left + m.widthIncludingTrailingWhitespace + 1, 27, tr.left + m.widthIncludingTrailingWhitespace + 2.4f, 45), white(.85f));

    dc->PushAxisAlignedClip(RectF(0, TOP - 4, W, H - FOOT), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    if (shown.empty()) {
        text(all.empty() ? L"Looking for your apps\x2026" : L"No app found. Press Enter to search the web.", p.label.p, RectF(0, TOP, W, TOP + 120), .75f);
    } else {
        float x = SIDE + selX.x * CW, y = TOP + selY.x * CH - scroll.x;
        dc->FillRoundedRectangle(RoundedRect(RectF(x + 3, y + 2, x + CW - 3, y + CH - 2), 9, 9), white(.15f));
    }
    int over = at(mx, my);
    std::lock_guard<std::mutex> g(lock);
    for (int i = 0; i < (int)shown.size(); i++) {
        auto r = cell(i);
        if (r.bottom < TOP - 4 || r.top > H - FOOT) continue;
        auto& n = *shown[i];
        if (i == over && i != selected) dc->FillRoundedRectangle(RoundedRect(RectF(r.left + 3, r.top + 2, r.right - 3, r.bottom - 2), 9, 9), white(.07f));
        if (!n.bitmap && n.icon) dc->CreateBitmapFromWicBitmap(n.icon.p, nullptr, n.bitmap.put());
        float s = pressed == i ? 15.f : 18.f, cx = (r.left + r.right) / 2, cy = r.top + 32;
        auto ir = RectF(cx - s, cy - s, cx + s, cy + s);
        if (n.bitmap) dc->DrawBitmap(n.bitmap.p, ir, k, D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC);
        else dc->FillRoundedRectangle(RoundedRect(ir, 8, 8), white(.12f));
        // Long names are cut at the end, short ones stand in the middle.
        Com<IDWriteTextLayout> t;
        if (SUCCEEDED(p.write->CreateTextLayout(n.name.c_str(), (UINT32)n.name.size(), p.title.p, CW - 12, 20, t.put()))) {
            t->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            t->SetFontSize(11.5f, {0, (UINT32)n.name.size()});
            dc->DrawTextLayout({r.left + 6, r.top + 58}, t.p, white(.93f));
        }
    }
    dc->PopAxisAlignedClip();
    dc->FillRectangle(RectF(0, H - FOOT, W, H - FOOT + 1), white(.1f));
    for (int i = 0; i < 5; i++) {
        auto r = power(i);
        bool on = in(r, mx, my);
        if (sure == i) b->SetColor(ColorF(1.f, .4f, .32f, .55f * k)), dc->FillRoundedRectangle(RoundedRect(r, 7, 7), b);
        else if (on) dc->FillRoundedRectangle(RoundedRect(r, 7, 7), white(.13f));
        text(sure == i ? L"Sure?" : POWER[i], p.label.p, r, on ? 1.f : .8f);
    }
}
void StartMenu::press() {
    pressed = at(mx, my);
    if (pressed >= 0) selected = pressed;
}
void StartMenu::release() {
    int i = at(mx, my), was = pressed;
    pressed = -1;
    if (i >= 0 && i == was) return run(i);
    for (int n = 0; n < 5; n++) {
        if (!in(power(n), mx, my)) continue;
        // Whatever ends your work needs a second click.
        if (n >= 3 && sure != n) {
            sure = n;
            SetTimer(app.host, SURE, 3000, nullptr);
            return;
        }
        sure = -1;
        close();
        if (n == 0 && !app.bars.empty()) app.settings.toggle(*app.bars[0], app.bars[0]->centreOf(app.bars[0]->scene.clockX()));
        else if (n == 1) LockWorkStation();
        else if (n == 2) std::thread([] { Sleep(400); SetSuspendState(FALSE, FALSE, FALSE); }).detach();
        else if (n >= 3) ShellExecuteW(nullptr, nullptr, L"shutdown.exe", n == 3 ? L"/r /t 0" : L"/s /t 0", nullptr, SW_HIDE);
        return;
    }
}
void StartMenu::other() {
    int i = at(mx, my);
    if (i < 0) return;
    selected = i;
    auto n = shown[i];
    bool on = isPinned(n->key, n->id);
    HMENU m = CreatePopupMenu();
    AppendMenuW(m, MF_STRING, 1, L"Open");
    AppendMenuW(m, MF_STRING, 2, on ? L"Unpin from the bar" : L"Pin to the bar");
    POINT p;
    GetCursorPos(&p);
    int r = TrackPopupMenu(m, TPM_RETURNCMD, p.x, p.y, 0, hwnd, nullptr);
    DestroyMenu(m);
    if (r == 1) run(i);
    if (r != 2) return;
    if (on) pins.erase(std::remove_if(pins.begin(), pins.end(), [&](const Pin& q) { return q.key == n->key || q.id == n->id; }), pins.end());
    else pins.push_back({n->key, n->id, n->name, n->launch});
    savePins();
    app.refresh();
}
void StartMenu::wheel(float n) { scroll.to = std::clamp(scroll.to - n * CH, 0.f, most()); }
void StartMenu::key(WPARAM k) {
    switch (k) {
    case VK_ESCAPE:
        if (query.empty()) return close();
        query.clear();
        filter();
        return show(0);
    case VK_RETURN: return run(shown.empty() ? -1 : selected);
    case VK_LEFT: return show(selected - 1);
    case VK_RIGHT: return show(selected + 1);
    case VK_UP: return show(selected >= COLS ? selected - COLS : selected);
    case VK_DOWN: return show(std::min(selected + COLS, (int)shown.size() - 1));
    }
}
void StartMenu::type(wchar_t c) {
    if (c == 8) { if (!query.empty()) query.pop_back(); }
    else if (c >= 32 && query.size() < 80) query += c;
    else return;
    selected = 0;
    filter();
    show(0);
}
