// The launcher: every installed program in groups, and a search for programs and files.
#include "app.h"
#include "files.h"
#include <algorithm>
#include <atomic>
#include <mutex>
#include <shlobj.h>
#include <shobjidl.h>
#include <thread>
using namespace D2D1;

static const PROPERTYKEY TARGET = {{0xB9B4B3FC, 0x2B51, 0x4A42, {0xB5, 0xD8, 0x32, 0x41, 0x46, 0xAF, 0xCF, 0x25}}, 2};
static const GUID ENUM_ITEMS = {0x94f60519, 0x2850, 0x4924, {0xaa, 0x5a, 0xd1, 0x5e, 0x84, 0x86, 0x80, 0x39}};
static const float SIDE = 22, HEAD = 30, top = 122, foot = 14, cw = 108, ch = 108, half = 27;
static const int cols = 7;
static const wchar_t* KINDS[] = {L"All", L"Games", L"Work", L"Create", L"Social", L"Developer", L"Utilities"};
static const int KINDN = 7;

static std::mutex lock;
static Items found;
static bool busy;

// Pictures for the files that were found, one after the other. A new search makes the old one stop.
static std::atomic<unsigned> round_{0};
static void picture(Items list) {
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
                Com<IWICBitmap> b = loadIcon(wic.p, i->launch);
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
// Windows does not say what a program is for, so this goes by where it lives and what it is called.
static int kindOf(const Item& i) {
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
void Launcher::scan() {
    scanned = GetTickCount64();
    {
        std::lock_guard<std::mutex> g(lock);
        if (busy) return;
        busy = true;
    }
    Items old = all;
    std::thread([old] {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
        if (SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) {
            Items list;
            Com<IShellItem> folder;
            Com<IEnumShellItems> e;
            if (SUCCEEDED(SHCreateItemFromParsingName(L"shell:AppsFolder", nullptr, __uuidof(IShellItem), folder.pv())) &&
                SUCCEEDED(folder->BindToHandler(nullptr, ENUM_ITEMS, __uuidof(IEnumShellItems), e.pv()))) {
                Com<IShellItem> i;
                while (e->Next(1, i.put(), nullptr) == S_OK) {
                    auto n = std::make_shared<Item>();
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
                Com<IWICBitmap> b = loadIcon(wic.p, n->launch);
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
void Launcher::take() {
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
void Launcher::filter() {
    std::wstring q = lower(query);
    while (!q.empty() && q.back() == L' ') q.pop_back();
    shown.clear();
    parts.clear();
    auto part = [&](const wchar_t* title, Items& items) {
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
    Items list, best, files;
    for (auto& i : all) if ((!kind || i->kind == kind) && (q.empty() || fits(lower(i->name), q))) list.push_back(i);
    if (!q.empty()) {
        std::stable_sort(list.begin(), list.end(), [&](auto& a, auto& b) { return fits(lower(a->name), q) > fits(lower(b->name), q); });
        if (!kind && app.set.files) {
            for (auto& h : findFiles(q, cols * 2)) {
                // Whoever was found a letter ago keeps the picture.
                std::shared_ptr<Item> f;
                for (auto& o : fileItems) if (o->launch == h.path) f = o;
                if (!f) {
                    f = std::make_shared<Item>();
                    f->name = h.name;
                    f->launch = f->key = f->id = h.path;
                    f->kind = -1;
                }
                files.push_back(f);
            }
            fileItems = files;
            Items bare;
            {
                std::lock_guard<std::mutex> g(lock);
                for (auto& f : files) if (!f->icon) bare.push_back(f);
            }
            picture(bare);
        }
        part(files.empty() ? nullptr : L"Apps", list);
        part(L"Files", files);
    } else {
        auto byName = [](auto& a, auto& b) { return CompareStringEx(LOCALE_NAME_USER_DEFAULT, NORM_IGNORECASE, a->name.c_str(), -1, b->name.c_str(), -1, nullptr, nullptr, 0) == CSTR_LESS_THAN; };
        if (!kind) {
            // What the user has pinned, in that order, and then what is used most.
            Items own;
            for (auto& p : pins)
                for (auto& i : all)
                    if ((i->key == p.key || (!p.id.empty() && i->id == p.id)) && std::find(own.begin(), own.end(), i) == own.end()) { own.push_back(i); break; }
            for (auto& i : all) if ((int)best.size() < cols && i->used > 0 && std::find(own.begin(), own.end(), i) == own.end()) best.push_back(i);
            part(L"Pinned", own);
            part(L"Suggestions", best);
        }
        std::stable_sort(list.begin(), list.end(), byName);
        part(parts.empty() ? nullptr : L"All apps", list);
    }
    for (auto& i : shown) i->open = i->kind >= 0 && openOne(*i);
    selected = std::clamp(selected, 0, std::max(0, (int)shown.size() - 1));
    scroll.to = std::clamp(scroll.to, 0.f, most());
    dirty = true;
}
void Launcher::where(int i, int& row, int& col) const {
    row = col = 0;
    for (auto& p : parts) if (i >= p.first) row = p.row + (i - p.first) / cols, col = (i - p.first) % cols;
}
int Launcher::index(int row, int col) const {
    int i = 0;
    for (auto& p : parts) if (row >= p.row) i = p.first + std::min((row - p.row) * cols + col, p.count - 1);
    return i;
}
float Launcher::rowY(int row) const {
    float y = 0;
    for (auto& p : parts) if (row >= p.row) y = p.y + (row - p.row) * ch;
    return y;
}
const Open* Launcher::openOne(const Item& i) const {
    for (auto& o : windows) if (!o.id.empty() && o.id == i.id) return &o;
    for (auto& o : windows) {
        if (o.key != i.key) continue;
        // One program can be behind several entries, such as the web apps of a browser. Then nobody knows whose window it is.
        bool alone = std::none_of(all.begin(), all.end(), [&](auto& x) { return x->key == i.key && x->id != i.id; });
        return alone ? &o : nullptr;
    }
    return nullptr;
}
D2D1_RECT_F Launcher::chip(int i) const {
    float w = (W - SIDE * 2) / KINDN;
    return RectF(SIDE + i * w + 2, 76, SIDE + (i + 1) * w - 2, 106);
}
D2D1_RECT_F Launcher::gear() const { return RectF(W - SIDE - 44, 18, W - SIDE, 62); }
void Launcher::toggle() {
    if (want) return close(true);
    app.settings.close();
    if (app.set.wallpaper && wallpaperChanged()) app.palette = wallpaperColours(app.wic.p), app.style();
    windows = openWindows();
    query.clear();
    kind = selected = 0;
    pressed = -1;
    scroll.jump(0);
    W = cols * cw + SIDE * 2;
    H = 680;
    filter();
    Panel::open(app.set.size);
    if (app.set.files) readFiles(app.host, WM_FOUND);
    if (GetTickCount64() - scanned > 60000) scan(); // something may have been installed
}
D2D1_RECT_F Launcher::cell(int i) const {
    int row, col;
    where(i, row, col);
    float x = SIDE + col * cw, y = top + rowY(row) - scroll.x;
    return RectF(x, y, x + cw, y + ch);
}
float Launcher::most() const { 
    if (shown.empty()) return 0;
    int row, col;
    where((int)shown.size() - 1, row, col);
    return std::max(0.f, rowY(row) + ch - (H - top - foot));
}
int Launcher::at(float x, float y) const {
    if (y < top || y > H - foot) return -1;
    for (int i = 0; i < (int)shown.size(); i++) if (in(cell(i), x, y)) return i;
    return -1;
}
void Launcher::show(int i) {
    if (shown.empty()) return;
    selected = std::clamp(i, 0, (int)shown.size() - 1);
    int row, col;
    where(selected, row, col);
    float y = rowY(row), room = H - top - foot;
    for (auto& p : parts) if (p.title && p.row == row) y -= HEAD; // with the heading above
    scroll.to = std::clamp(scroll.to, std::min(y, rowY(row) + ch - room), y);
    scroll.to = std::clamp(scroll.to, 0.f, most());
}
// `anew`: start it even if it is open already.
void Launcher::run(int i, bool anew) {
    if (i >= 0 && i < (int)shown.size()) {
        auto& n = *shown[i];
        if (n.kind >= 0) {
            n.used++;
            WritePrivateProfileStringW(L"used", n.id.c_str(), std::to_wstring(n.used).c_str(), dataFile(L"winglass.ini").c_str());
        }
        const Open* o = n.kind >= 0 && app.set.switchTo && !anew ? openOne(n) : nullptr;
        if (o && IsWindow(o->window)) bring(*o);
        else ::start(n.launch);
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
bool Launcher::moving(float dt) {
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
void Launcher::paint(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* b, float k) {
    auto& p = app.paint;
    auto white = [&](float o) { b->SetColor(ColorF(1.f, 1.f, 1.f, o * k)); return b; };
    auto text = [&](const std::wstring& t, IDWriteTextFormat* f, D2D1_RECT_F r, float o) { dc->DrawText(t.c_str(), (UINT32)t.size(), f, r, white(o), D2D1_DRAW_TEXT_OPTIONS_CLIP); };
    // The search field.
    auto f = RoundedRect(RectF(SIDE, 18, W - SIDE - 54, 62), 12, 12);
    dc->FillRoundedRectangle(f, white(.1f));
    dc->DrawRoundedRectangle(f, white(.18f), 1);
    dc->DrawEllipse(Ellipse({SIDE + 23, 38}, 6.5f, 6.5f), white(.75f), 1.8f);
    dc->DrawLine({SIDE + 28, 43}, {SIDE + 33, 48}, white(.75f), 1.8f);
    auto tr = RectF(SIDE + 46, 18, W - SIDE - 66, 62);
    text(query.empty() ? (app.set.files ? L"Search apps and files" : L"Search apps") : query, p.search.p, tr, query.empty() ? .5f : 1);
    Com<IDWriteTextLayout> l;
    DWRITE_TEXT_METRICS m{};
    if (SUCCEEDED(p.write->CreateTextLayout(query.c_str(), (UINT32)query.size(), p.search.p, 640, 44, l.put()))) l->GetMetrics(&m);
    dc->FillRectangle(RectF(tr.left + m.widthIncludingTrailingWhitespace + 1, 29, tr.left + m.widthIncludingTrailingWhitespace + 2.6f, 51), white(.9f));
    // The way to the settings: three sliders.
    auto g_ = gear();
    dc->FillRoundedRectangle(RoundedRect(g_, 12, 12), white(in(g_, mx, my) ? .2f : .1f));
    dc->DrawRoundedRectangle(RoundedRect(g_, 12, 12), white(.18f), 1);
    for (int i = 0; i < 3; i++) {
        float x = (g_.left + g_.right) / 2, y = 32.f + i * 8;
        dc->DrawLine({x - 9, y}, {x + 9, y}, white(.55f), 1.7f);
        dc->FillEllipse(Ellipse({x + (i == 1 ? -4.f : 4.f), y}, 2.9f, 2.9f), white(1));
    }

    dc->PushAxisAlignedClip(RectF(0, top - 4, W, H - foot), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    if (shown.empty()) {
        text(all.empty() ? L"Looking for your apps\x2026" : L"Nothing found. Press Enter to search the web.", p.label.p, RectF(0, top, W, top + 120), .75f);
    } else {
        float x = selX.x, y = top + selY.x - scroll.x;
        dc->FillRoundedRectangle(RoundedRect(RectF(x + 3, y + 2, x + cw - 3, y + ch - 2), 13, 13), white(.17f));
    }
    for (auto& q : parts) if (q.title) text(q.title, p.title.p, RectF(SIDE + 8, top + q.y - HEAD - scroll.x, W, top + q.y - scroll.x), .6f);
    int over = at(mx, my);
    std::lock_guard<std::mutex> g(lock);
    for (int i = 0; i < (int)shown.size(); i++) {
        auto r = cell(i);
        if (r.bottom < top - 4 || r.top > H - foot) continue;
        auto& n = *shown[i];
        if (i == over && i != selected) dc->FillRoundedRectangle(RoundedRect(RectF(r.left + 3, r.top + 2, r.right - 3, r.bottom - 2), 13, 13), white(.08f));
        if (!n.bitmap && n.icon) dc->CreateBitmapFromWicBitmap(n.icon.p, nullptr, n.bitmap.put());
        float s = pressed == i ? half * .84f : half, cx = (r.left + r.right) / 2, cy = r.top + half + 13;
        auto ir = RectF(cx - s, cy - s, cx + s, cy + s);
        if (n.bitmap) dc->DrawBitmap(n.bitmap.p, ir, k, D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC);
        else dc->FillRoundedRectangle(RoundedRect(ir, 8, 8), white(.12f));
        // Long names are cut at the end, short ones stand in the middle.
        Com<IDWriteTextLayout> t;
        if (SUCCEEDED(p.write->CreateTextLayout(n.name.c_str(), (UINT32)n.name.size(), p.title.p, cw - 12, 20, t.put()))) {
            t->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            t->SetFontSize(12, {0, (UINT32)n.name.size()});
            // A dot for what is open already.
            if (n.open) b->SetColor(ColorF(p.accent.r, p.accent.g, p.accent.b, k)), dc->FillEllipse(Ellipse({cx, r.bottom - 8}, 2.2f, 2.2f), b);
            dc->DrawTextLayout({r.left + 6, r.top + half * 2 + 21}, t.p, white(.93f));
        }
    }
    dc->PopAxisAlignedClip();
    for (int i = 0; i < KINDN; i++) {
        auto r = chip(i);
        auto t = RoundedRect(r, 15, 15);
        if (kind == i) b->SetColor(ColorF(p.accent.r, p.accent.g, p.accent.b, .36f * k)), dc->FillRoundedRectangle(t, b);
        else dc->FillRoundedRectangle(t, white(in(r, mx, my) ? .15f : .07f));
        text(KINDS[i], p.label.p, r, kind == i ? 1.f : .8f);
    }
}
void Launcher::press() {
    pressed = at(mx, my);
    if (pressed >= 0) selected = pressed;
}
void Launcher::release() {
    int i = at(mx, my), was = pressed;
    pressed = -1;
    dirty = true;
    if (i >= 0 && i == was) return run(i, GetKeyState(VK_SHIFT) < 0);
    if (in(gear(), mx, my)) {
        close();
        return app.settings.toggle();
    }
    for (int n = 0; n < KINDN; n++) if (in(chip(n), mx, my)) kind = n, selected = 0, scroll.to = 0, filter();
}
void Launcher::other() {
    int i = at(mx, my);
    if (i < 0) return;
    selected = i;
    auto n = shown[i];
    bool file = n->kind < 0;
    bool on = isPinned(n->key, n->id);
    HMENU m = CreatePopupMenu();
    AppendMenuW(m, MF_STRING, 1, n->open ? L"Switch to it" : L"Open");
    if (n->open) AppendMenuW(m, MF_STRING, 4, L"Open a new window");
    if (file) AppendMenuW(m, MF_STRING, 3, L"Show in folder");
    else AppendMenuW(m, MF_STRING, 2, on ? L"Unpin" : L"Pin to the top");
    POINT p;
    GetCursorPos(&p);
    int r = TrackPopupMenu(m, TPM_RETURNCMD, p.x, p.y, 0, hwnd, nullptr);
    DestroyMenu(m);
    if (r == 1 || r == 4) return run(i, r == 4);
    if (r == 3) {
        ShellExecuteW(nullptr, L"open", L"explorer.exe", (L"/select,\"" + n->launch + L"\"").c_str(), nullptr, SW_SHOWNORMAL);
        close();
    }
    if (r != 2) return;
    if (on) pins.erase(std::remove_if(pins.begin(), pins.end(), [&](const Pin& q) { return q.key == n->key || q.id == n->id; }), pins.end());
    else pins.push_back({n->key, n->id, n->name, n->launch});
    savePins();
    filter();
}
void Launcher::wheel(float n) { scroll.to = std::clamp(scroll.to - n * ch, 0.f, most()); }
void Launcher::key(WPARAM k) {
    switch (k) {
    case VK_ESCAPE:
        if (query.empty()) return close(true);
        query.clear();
        filter();
        return show(0);
    case VK_RETURN: return run(shown.empty() ? -1 : selected, GetKeyState(VK_SHIFT) < 0);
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
        kind = (kind + (GetKeyState(VK_SHIFT) < 0 ? KINDN - 1 : 1)) % KINDN;
        selected = 0;
        scroll.to = 0;
        return filter();
    }
}
void Launcher::type(wchar_t c) {
    if (c == 8) { if (!query.empty()) query.pop_back(); }
    else if (c >= 32 && query.size() < 80) query += c;
    else return;
    selected = 0;
    filter();
    show(0);
}
