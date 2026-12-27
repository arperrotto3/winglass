// The Start menu: every installed program, a search, and the power buttons.
#include "app.h"
#include "files.h"
#include <algorithm>
#include <map>
#include <atomic>
#include <mutex>
#include <powrprof.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <thread>
using namespace D2D1;

static const PROPERTYKEY TARGET = {{0xB9B4B3FC, 0x2B51, 0x4A42, {0xB5, 0xD8, 0x32, 0x41, 0x46, 0xAF, 0xCF, 0x25}}, 2};
static const GUID ENUM_ITEMS = {0x94f60519, 0x2850, 0x4924, {0xaa, 0x5a, 0xd1, 0x5e, 0x84, 0x86, 0x80, 0x39}};
static const float SIDE = 18, HEAD = 28;
static const wchar_t* KINDS[] = {L"All", L"Games", L"Work", L"Create", L"Social", L"Developer", L"Utilities"};
static const int KINDN = 7;
static const wchar_t* POWER[] = {L"Settings", L"Lock", L"Sleep", L"Restart", L"Shut down"};

static std::mutex lock;
static std::vector<std::shared_ptr<StartItem>> found;
static bool busy;

// Pictures for the files that were found, one after the other. A new search makes the old one stop.
static std::atomic<unsigned> round_{0};
static void picture(std::vector<std::shared_ptr<StartItem>> list) {
    unsigned mine = ++round_;
    if (list.empty()) return;
    std::thread([mine, list] {
        Sleep(60); // somebody may still be typing
        if (mine != round_ || FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return;
        {
            Com<IWICImagingFactory> wic;
            CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, __uuidof(IWICImagingFactory), wic.pv());
            for (auto& i : list) {
                if (!wic || mine != round_) break;
                Com<IWICBitmap> b = loadIcon(wic.p, i->launch, 96);
                {
                    std::lock_guard<std::mutex> g(lock);
                    i->icon = b;
                }
                PostMessageW(app.host, WM_FOUND, 0, 0);
            }
        }
        CoUninitialize();
    }).detach();
}

static std::wstring take_(wchar_t* p) {
    std::wstring s = p ? p : L"";
    CoTaskMemFree(p);
    return s;
}
StartMenu::StartMenu(bool large) : big(large), cols(large ? 7 : 6), cw(large ? 106.f : 96.f), ch(large ? 104.f : 88.f), top(large ? 110.f : 74.f), foot(large ? 12.f : 50.f), half(large ? 25.f : 18.f) {
    centred = large;
}
// Windows does not say what a program is for, so this goes by where it lives and what it is called.
static int kindOf(const StartItem& i) {
    std::wstring t = lower(i.name) + L"|" + i.key + L"|" + i.id;
    auto any = [&](std::initializer_list<const wchar_t*> words) { return std::any_of(words.begin(), words.end(), [&](const wchar_t* w) { return t.find(w) != std::wstring::npos; }); };
    if (any({L"steamapps", L"steam://", L"\\epic games\\", L"epicgames", L"riot games", L"battlestate", L"battle.net", L"ubisoft", L"ea games", L"rockstar", L"xbox", L"gog galaxy", L"minecraft", L"iracing", L"\\steam.exe", L"nvidia app"})) return 1;
    if (any({L"discord", L"slack", L"teams", L"telegram", L"whatsapp", L"messenger", L"zoom", L"skype", L"signal", L"instagram"})) return 4;
    if (any({L"visual studio", L"code.exe", L"\\git\\", L"github", L"python", L"node.js", L"docker", L"terminal", L"powershell", L"jetbrains", L"unreal", L"unity", L"cursor", L"android studio", L"wsl", L"postman"})) return 5;
    if (any({L"photoshop", L"adobe", L"blender", L"gimp", L"davinci", L"obs", L"paint", L"figma", L"audacity", L"premiere", L"capcut", L"clipchamp", L"photos", L"camera", L"spotify", L"vlc"})) return 3;
    if (any({L"\\windows\\", L"windowsapps\\microsoft.windows", L"microsoft.windows", L"settings", L"calculator", L"7-zip", L"nvidia", L"logitech", L"razer", L"corsair", L"control panel"})) return 6;
    if (any({L"office", L"word", L"excel", L"powerpoint", L"outlook", L"onenote", L"notion", L"acrobat", L"chrome", L"edge", L"firefox", L"claude", L"chatgpt", L"drive", L"calendar", L"mail"})) return 2;
    return 0;
}
void StartMenu::scan() {
    scanned = GetTickCount64();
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
                    // A game of Steam or Epic is a link to its launcher.
                    bool game = target.rfind(L"steam://", 0) == 0 || target.rfind(L"com.epicgames", 0) == 0;
                    if (!target.empty() && !game && ext != L".exe" && ext != L".msc") continue;
                    if (lower(n->name).find(L"uninstall") != std::wstring::npos) continue;
                    n->launch = L"shell:AppsFolder\\" + n->id;
                    n->id = lower(n->id);
                    n->key = target.empty() ? n->id : target;
                    n->kind = kindOf(*n);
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
                Com<IWICBitmap> b = loadIcon(wic.p, n->launch, 96);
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
    parts.clear();
    auto part = [&](const wchar_t* title, std::vector<std::shared_ptr<StartItem>>& items) {
        if (items.empty()) return;
        Part p{title, (int)shown.size(), (int)items.size(), 0, title ? HEAD : 0};
        if (!parts.empty()) {
            auto& last = parts.back();
            int rows = (last.count + cols - 1) / cols;
            p.row = last.row + rows;
            p.y += last.y + rows * ch;
        }
        parts.push_back(p);
        shown.insert(shown.end(), items.begin(), items.end());
    };
    std::vector<std::shared_ptr<StartItem>> list, best, files;
    for (auto& i : all) if ((!kind || i->kind == kind) && (q.empty() || fits(lower(i->name), q))) list.push_back(i);
    if (!q.empty()) {
        std::stable_sort(list.begin(), list.end(), [&](auto& a, auto& b) { return fits(lower(a->name), q) > fits(lower(b->name), q); });
        if (!kind) {
            for (auto& h : findFiles(q, cols * 2)) {
                // Whoever was found a letter ago keeps the picture.
                std::shared_ptr<StartItem> f;
                for (auto& o : fileItems) if (o->launch == h.path) f = o;
                if (!f) {
                    f = std::make_shared<StartItem>();
                    f->name = h.name;
                    f->launch = f->key = f->id = h.path;
                    f->kind = -1;
                }
                files.push_back(f);
            }
            fileItems = files;
            std::vector<std::shared_ptr<StartItem>> bare;
            {
                std::lock_guard<std::mutex> g(lock);
                for (auto& f : files) if (!f->icon) bare.push_back(f);
            }
            picture(bare);
        }
        part(files.empty() ? nullptr : L"Apps", list);
        part(L"Files", files);
    } else if (big && !kind) {
        // First what is used most, then what is pinned.
        for (int turn = 0; turn < 2; turn++)
            for (auto& i : all)
                if ((int)best.size() < cols && (turn ? isPinned(i->key, i->id) : i->used > 0) && std::find(best.begin(), best.end(), i) == best.end()) best.push_back(i);
        part(L"Suggestions", best);
    }
    if (q.empty()) {
        if (big) std::stable_sort(list.begin(), list.end(), [](auto& a, auto& b) { return CompareStringEx(LOCALE_NAME_USER_DEFAULT, NORM_IGNORECASE, a->name.c_str(), -1, b->name.c_str(), -1, nullptr, nullptr, 0) == CSTR_LESS_THAN; });
        part(best.empty() ? nullptr : L"All apps", list);
    }
    selected = std::clamp(selected, 0, std::max(0, (int)shown.size() - 1));
    scroll.to = std::clamp(scroll.to, 0.f, most());
    dirty = true;
}
void StartMenu::where(int i, int& row, int& col) const {
    row = col = 0;
    for (auto& p : parts) if (i >= p.first) row = p.row + (i - p.first) / cols, col = (i - p.first) % cols;
}
int StartMenu::index(int row, int col) const {
    int i = 0;
    for (auto& p : parts) if (row >= p.row) i = p.first + std::min((row - p.row) * cols + col, p.count - 1);
    return i;
}
float StartMenu::rowY(int row) const {
    float y = 0;
    for (auto& p : parts) if (row >= p.row) y = p.y + (row - p.row) * ch;
    return y;
}
D2D1_RECT_F StartMenu::chip(int i) const {
    float w = (W - SIDE * 2) / KINDN;
    return RectF(SIDE + i * w + 2, 65, SIDE + (i + 1) * w - 2, 94);
}
void StartMenu::toggle(Bar& from) {
    if (want) return close();
    app.closePanels(this);
    query.clear();
    kind = 0;
    selected = 0;
    sure = -1;
    scroll.jump(0);
    filter();
    W = cols * cw + SIDE * 2;
    H = big ? 640 : top + ch * 5 + foot + 6;
    open(from, big ? (from.area.right - from.area.left) / from.scale / 2 : from.centreOf(W / 2 - 4));
    readFiles(app.host, WM_FOUND);
    if (GetTickCount64() - scanned > 60000) scan(); // something may have been installed
}
D2D1_RECT_F StartMenu::cell(int i) const {
    int row, col;
    where(i, row, col);
    float x = SIDE + col * cw, y = top + rowY(row) - scroll.x;
    return RectF(x, y, x + cw, y + ch);
}
D2D1_RECT_F StartMenu::power(int i) const {
    float w = 84, x = i ? W - SIDE - (5 - i) * w : SIDE;
    return RectF(x, H - foot + 9, x + w - 4, H - 11);
}
float StartMenu::most() const { 
    if (shown.empty()) return 0;
    int row, col;
    where((int)shown.size() - 1, row, col);
    return std::max(0.f, rowY(row) + ch - (H - top - foot));
}
int StartMenu::at(float x, float y) const {
    if (y < top || y > H - foot) return -1;
    for (int i = 0; i < (int)shown.size(); i++) if (in(cell(i), x, y)) return i;
    return -1;
}
void StartMenu::show(int i) {
    if (shown.empty()) return;
    selected = std::clamp(i, 0, (int)shown.size() - 1);
    int row, col;
    where(selected, row, col);
    float y = rowY(row), room = H - top - foot;
    for (auto& p : parts) if (p.title && p.row == row) y -= HEAD; // with the heading above
    scroll.to = std::clamp(scroll.to, std::min(y, rowY(row) + ch - room), y);
    scroll.to = std::clamp(scroll.to, 0.f, most());
}
void StartMenu::run(int i) {
    if (i >= 0 && i < (int)shown.size()) {
        auto& n = *shown[i];
        if (n.kind >= 0) {
            n.used++;
            WritePrivateProfileStringW(L"used", n.id.c_str(), std::to_wstring(n.used).c_str(), dataFile(L"winglass.ini").c_str());
        }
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
    if (!shown.empty()) {
        int row, col;
        where(selected, row, col);
        selX.to = SIDE + col * cw;
        selY.to = rowY(row);
        if (a.x < .1f) selX.jump(selX.to), selY.jump(selY.to);
    }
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
    text(query.empty() ? L"Search your apps and files" : query, p.title.p, tr, query.empty() ? .5f : 1);
    Com<IDWriteTextLayout> l;
    DWRITE_TEXT_METRICS m{};
    if (SUCCEEDED(p.write->CreateTextLayout(query.c_str(), (UINT32)query.size(), p.title.p, 500, 40, l.put()))) l->GetMetrics(&m);
    dc->FillRectangle(RectF(tr.left + m.widthIncludingTrailingWhitespace + 1, 27, tr.left + m.widthIncludingTrailingWhitespace + 2.4f, 45), white(.85f));

    dc->PushAxisAlignedClip(RectF(0, top - 4, W, H - foot), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    if (shown.empty()) {
        text(all.empty() ? L"Looking for your apps\x2026" : L"Nothing found. Press Enter to search the web.", p.label.p, RectF(0, top, W, top + 120), .75f);
    } else {
        float x = selX.x, y = top + selY.x - scroll.x;
        dc->FillRoundedRectangle(RoundedRect(RectF(x + 3, y + 2, x + cw - 3, y + ch - 2), 9, 9), white(.15f));
    }
    for (auto& q : parts) if (q.title) text(q.title, p.title.p, RectF(SIDE + 8, top + q.y - HEAD - scroll.x, W, top + q.y - scroll.x), .6f);
    int over = at(mx, my);
    std::lock_guard<std::mutex> g(lock);
    for (int i = 0; i < (int)shown.size(); i++) {
        auto r = cell(i);
        if (r.bottom < top - 4 || r.top > H - foot) continue;
        auto& n = *shown[i];
        if (i == over && i != selected) dc->FillRoundedRectangle(RoundedRect(RectF(r.left + 3, r.top + 2, r.right - 3, r.bottom - 2), 9, 9), white(.07f));
        if (!n.bitmap && n.icon) dc->CreateBitmapFromWicBitmap(n.icon.p, nullptr, n.bitmap.put());
        float s = pressed == i ? half * .84f : half, cx = (r.left + r.right) / 2, cy = r.top + half + 14;
        auto ir = RectF(cx - s, cy - s, cx + s, cy + s);
        if (n.bitmap) dc->DrawBitmap(n.bitmap.p, ir, k, D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC);
        else dc->FillRoundedRectangle(RoundedRect(ir, 8, 8), white(.12f));
        // Long names are cut at the end, short ones stand in the middle.
        Com<IDWriteTextLayout> t;
        if (SUCCEEDED(p.write->CreateTextLayout(n.name.c_str(), (UINT32)n.name.size(), p.title.p, cw - 12, 20, t.put()))) {
            t->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            t->SetFontSize(11.5f, {0, (UINT32)n.name.size()});
            dc->DrawTextLayout({r.left + 6, r.top + half * 2 + 22}, t.p, white(.93f));
        }
    }
    dc->PopAxisAlignedClip();
    if (big) {
        for (int i = 0; i < KINDN; i++) {
            auto r = chip(i);
            auto t = RoundedRect(r, 14, 14);
            if (kind == i) b->SetColor(ColorF(p.r.x, p.g.x, p.b.x, .34f * k)), dc->FillRoundedRectangle(t, b);
            else dc->FillRoundedRectangle(t, white(in(r, mx, my) ? .14f : .07f));
            text(KINDS[i], p.label.p, r, kind == i ? 1.f : .8f);
        }
        return;
    }
    dc->FillRectangle(RectF(0, H - foot, W, H - foot + 1), white(.1f));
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
    if (big) {
        for (int n = 0; n < KINDN; n++) if (in(chip(n), mx, my)) kind = n, selected = 0, scroll.to = 0, filter();
        return;
    }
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
    bool file = n->kind < 0;
    bool on = isPinned(n->key, n->id);
    HMENU m = CreatePopupMenu();
    AppendMenuW(m, MF_STRING, 1, L"Open");
    if (file) AppendMenuW(m, MF_STRING, 3, L"Show in folder");
    else AppendMenuW(m, MF_STRING, 2, on ? L"Unpin from the bar" : L"Pin to the bar");
    POINT p;
    GetCursorPos(&p);
    int r = TrackPopupMenu(m, TPM_RETURNCMD, p.x, p.y, 0, hwnd, nullptr);
    DestroyMenu(m);
    if (r == 1) run(i);
    if (r == 3) {
        ShellExecuteW(nullptr, L"open", L"explorer.exe", (L"/select,\"" + n->launch + L"\"").c_str(), nullptr, SW_SHOWNORMAL);
        close();
    }
    if (r != 2) return;
    if (on) pins.erase(std::remove_if(pins.begin(), pins.end(), [&](const Pin& q) { return q.key == n->key || q.id == n->id; }), pins.end());
    else pins.push_back({n->key, n->id, n->name, n->launch});
    savePins();
    app.refresh();
    if (big) filter();
}
void StartMenu::wheel(float n) { scroll.to = std::clamp(scroll.to - n * ch, 0.f, most()); }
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
    case VK_UP:
    case VK_DOWN: {
        int row, col;
        where(selected, row, col);
        if (k == VK_DOWN) return show(index(row + 1, col));
        return row ? show(index(row - 1, col)) : void();
    }
    case VK_TAB:
        if (!big) return;
        kind = (kind + (GetKeyState(VK_SHIFT) < 0 ? KINDN - 1 : 1)) % KINDN;
        selected = 0;
        scroll.to = 0;
        return filter();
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
