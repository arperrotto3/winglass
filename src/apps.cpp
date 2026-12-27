#include "apps.h"
#include <algorithm>
#include <appmodel.h>
#include <cstdio>
#include <map>
#include <dwmapi.h>
#include <propkey.h>
#include <propsys.h>
#include <shlobj.h>
#include <shobjidl.h>

static const PROPERTYKEY APP_ID = {{0x9F4C2855, 0x9F79, 0x4B39, {0xA8, 0xD0, 0xE1, 0xD4, 0x2D, 0xE1, 0xD5, 0xF3}}, 5};

std::wstring lower(std::wstring s) {
    if (!s.empty()) CharLowerBuffW(&s[0], (DWORD)s.size());
    return s;
}
static std::wstring stem(const std::wstring& path) {
    size_t a = path.find_last_of(L"\\/");
    std::wstring n = a == std::wstring::npos ? path : path.substr(a + 1);
    size_t dot = n.find_last_of(L'.');
    return dot == std::wstring::npos ? n : n.substr(0, dot);
}
// The path of the program, and for a packaged one its id: its path changes with every update.
static std::wstring programOf(HWND w, std::wstring& package) {
    DWORD pid = 0;
    GetWindowThreadProcessId(w, &pid);
    HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!p) return L"";
    wchar_t b[1024];
    DWORD n = 1024;
    BOOL ok = QueryFullProcessImageNameW(p, 0, b, &n);
    std::wstring path = ok ? std::wstring(b, n) : L"";
    UINT32 m = 1024;
    if (GetApplicationUserModelId(p, &m, b) == ERROR_SUCCESS) package = b;
    CloseHandle(p);
    return path;
}
static std::wstring textOf(IPropertyStore* s, const PROPERTYKEY& k) {
    PROPVARIANT v;
    PropVariantInit(&v);
    std::wstring t;
    if (SUCCEEDED(s->GetValue(k, &v)) && v.vt == VT_LPWSTR && v.pwszVal) t = v.pwszVal;
    PropVariantClear(&v);
    return t;
}
static std::wstring appIdOf(HWND w) {
    Com<IPropertyStore> s;
    return FAILED(SHGetPropertyStoreForWindow(w, __uuidof(IPropertyStore), s.pv())) ? L"" : textOf(s.p, APP_ID);
}

// `what` is a path or a shell:AppsFolder address.
Com<IWICBitmap> loadIcon(IWICImagingFactory* wic, const std::wstring& what, int px) {
    Com<IWICBitmap> out;
    Com<IShellItemImageFactory> f;
    if (SUCCEEDED(SHCreateItemFromParsingName(what.c_str(), nullptr, __uuidof(IShellItemImageFactory), f.pv()))) {
        HBITMAP h = nullptr;
        SIZE s{px, px};
        if (SUCCEEDED(f->GetImage(s, SIIGBF_ICONONLY, &h)) && h) {
            wic->CreateBitmapFromHBITMAP(h, nullptr, WICBitmapUsePremultipliedAlpha, out.put());
            DeleteObject(h);
        }
    }
    if (!out) {
        SHFILEINFOW i{};
        if (SHGetFileInfoW(what.c_str(), 0, &i, sizeof i, SHGFI_ICON | SHGFI_LARGEICON) && i.hIcon) {
            wic->CreateBitmapFromHICON(i.hIcon, out.put());
            DestroyIcon(i.hIcon);
        }
    }
    if (!out) return out;
    // Direct2D wants exactly this pixel format.
    Com<IWICFormatConverter> c;
    Com<IWICBitmap> same;
    if (SUCCEEDED(wic->CreateFormatConverter(c.put())) &&
        SUCCEEDED(c->Initialize(out.p, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)))
        wic->CreateBitmapFromSource(c.p, WICBitmapCacheOnLoad, same.put());
    return same;
}

static std::map<std::wstring, Com<IWICBitmap>> icons;
Com<IWICBitmap> iconOf(IWICImagingFactory* wic, const std::wstring& what, int px) {
    auto it = icons.find(what);
    return it != icons.end() ? it->second : icons[what] = loadIcon(wic, what, px);
}
void forgetIcons() { icons.clear(); }

// ---- pins

std::vector<Pin> pins;
bool isPinned(const std::wstring& key, const std::wstring& id) {
    return std::any_of(pins.begin(), pins.end(), [&](const Pin& p) { return p.key == key || (!id.empty() && p.id == id); });
}
static void pinsOfWindows() {
    wchar_t* roaming = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &roaming))) return;
    std::wstring dir = std::wstring(roaming) + L"\\Microsoft\\Internet Explorer\\Quick Launch\\User Pinned\\TaskBar\\";
    CoTaskMemFree(roaming);
    WIN32_FIND_DATAW d;
    HANDLE h = FindFirstFileW((dir + L"*.lnk").c_str(), &d);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        std::wstring link = dir + d.cFileName;
        Com<IShellLinkW> l;
        Com<IPersistFile> f;
        Com<IPropertyStore> s;
        Pin p;
        wchar_t target[MAX_PATH] = L"";
        if (SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, __uuidof(IShellLinkW), l.pv())) &&
            SUCCEEDED(l->QueryInterface(__uuidof(IPersistFile), f.pv())) && SUCCEEDED(f->Load(link.c_str(), STGM_READ))) {
            l->GetPath(target, MAX_PATH, nullptr, 0);
            if (SUCCEEDED(l->QueryInterface(__uuidof(IPropertyStore), s.pv()))) p.id = lower(textOf(s.p, APP_ID));
        }
        if (!*target) {
            // The pin of File Explorer names no program.
            GetWindowsDirectoryW(target, MAX_PATH);
            lstrcatW(target, L"\\explorer.exe");
        }
        p.key = lower(target);
        p.name = stem(d.cFileName);
        p.launch = link;
        if (!isPinned(p.key, L"")) pins.push_back(p);
    } while (FindNextFileW(h, &d));
    FindClose(h);
}
void loadPins() {
    FILE* f = _wfopen(dataFile(L"pins.txt").c_str(), L"rb");
    if (!f) return pinsOfWindows();
    std::string all;
    char b[4096];
    for (size_t n; (n = fread(b, 1, sizeof b, f)) > 0;) all.append(b, n);
    fclose(f);
    std::wstring t(all.size(), 0);
    t.resize(all.empty() ? 0 : MultiByteToWideChar(CP_UTF8, 0, all.data(), (int)all.size(), &t[0], (int)t.size()));
    for (size_t at = 0; at < t.size();) {
        size_t end = std::min(t.find(L'\n', at), t.size());
        std::wstring part[4];
        int i = 0;
        for (size_t c = at; c < end; c++) {
            if (t[c] == L'\t') { if (++i > 3) break; }
            else part[i] += t[c];
        }
        if (i == 3 && !part[0].empty()) pins.push_back({part[0], part[1], part[2], part[3]});
        at = end + 1;
    }
}
void savePins() {
    std::wstring t;
    for (auto& p : pins) t += p.key + L"\t" + p.id + L"\t" + p.name + L"\t" + p.launch + L"\n";
    std::string b(t.size() * 3 + 1, 0);
    b.resize(t.empty() ? 0 : WideCharToMultiByte(CP_UTF8, 0, t.data(), (int)t.size(), &b[0], (int)b.size(), nullptr, nullptr));
    if (FILE* f = _wfopen(dataFile(L"pins.txt").c_str(), L"wb")) {
        fwrite(b.data(), 1, b.size(), f);
        fclose(f);
    }
}

// ---- windows

static bool belongsOnBar(HWND w) {
    if (!IsWindowVisible(w)) return false;
    LONG_PTR ex = GetWindowLongPtrW(w, GWL_EXSTYLE);
    if (ex & WS_EX_TOOLWINDOW) return false;
    if (!(ex & WS_EX_APPWINDOW) && (GetWindow(w, GW_OWNER) || ex & WS_EX_NOACTIVATE)) return false;
    // Hidden by Windows: a suspended Store app, or one on another desktop.
    DWORD cloaked = 0;
    DwmGetWindowAttribute(w, DWMWA_CLOAKED, &cloaked, sizeof cloaked);
    return !cloaked && GetWindowTextLengthW(w) > 0;
}

std::vector<Open> openWindows() {
    std::vector<HWND> all;
    EnumWindows([](HWND w, LPARAM l) -> BOOL {
        if (belongsOnBar(w)) reinterpret_cast<std::vector<HWND>*>(l)->push_back(w);
        return TRUE;
    }, reinterpret_cast<LPARAM>(&all));
    // Asking every window for its program each time would be slow; a window never changes it.
    static std::map<HWND, Open> known;
    std::map<HWND, Open> next;
    std::vector<Open> out;
    for (HWND w : all) {
        auto it = known.find(w);
        Open o;
        if (it != known.end()) {
            o = it->second;
        } else {
            std::wstring package, path = programOf(w, package);
            o.window = w;
            o.key = lower(path);
            o.launch = path;
            o.name = stem(path);
            std::wstring id = appIdOf(w);
            o.id = lower(id);
            bool frame = stem(o.key) == L"applicationframehost";
            if (frame) package = id;
            if (!package.empty()) o.key = o.id = lower(package), o.launch = L"shell:AppsFolder\\" + package;
            else if (frame) o.key.clear();
            if (frame) {
                wchar_t t[128] = L"";
                GetWindowTextW(w, t, 128);
                o.name = t;
            }
        }
        next[w] = o;
        if (!o.key.empty()) out.push_back(o);
    }
    known.swap(next);
    return out;
}

bool refreshApps(std::vector<App>& apps, const std::vector<Open>& open, IWICImagingFactory* wic, int px) {
    bool changed = false;
    std::vector<std::vector<HWND>> before;
    for (auto& a : apps) {
        before.push_back(std::move(a.windows));
        a.windows.clear();
        a.pinned = isPinned(a.key, a.id);
    }
    size_t known = apps.size();
    auto same = [](const App& a, const std::wstring& key, const std::wstring& id) { return a.key == key || (!id.empty() && a.id == id); };
    for (auto& p : pins) {
        if (std::any_of(apps.begin(), apps.end(), [&](const App& a) { return same(a, p.key, p.id); })) continue;
        App a;
        a.key = p.key;
        a.id = p.id;
        a.name = p.name;
        a.launch = p.launch;
        a.pinned = true;
        bool path = p.key.find(L'\\') != std::wstring::npos;
        if (path) a.icon = iconOf(wic, p.key, px);
        if (!a.icon) a.icon = iconOf(wic, p.launch, px);
        apps.push_back(std::move(a));
    }
    for (auto& o : open) {
        auto it = std::find_if(apps.begin(), apps.end(), [&](const App& a) { return same(a, o.key, o.id); });
        if (it == apps.end()) {
            App a;
            a.key = o.key;
            a.id = o.id;
            a.launch = o.launch;
            a.name = o.name;
            a.icon = iconOf(wic, o.launch, px);
            apps.push_back(std::move(a));
            it = apps.end() - 1;
        }
        it->windows.push_back(o.window);
    }
    changed = apps.size() != known;
    for (size_t i = 0; i < apps.size(); i++) {
        App& a = apps[i];
        // The order of windows changes with every click; which ones there are does not.
        std::sort(a.windows.begin(), a.windows.end());
        if (i < known && before[i] != a.windows) changed = true;
        a.gone = !a.pinned && a.windows.empty();
        float to = a.gone ? 0.f : 1.f;
        if (to != a.size.to) changed = true;
        a.size.to = to;
    }
    return changed;
}

void showApp(App& a, HWND front) {
    if (a.windows.empty()) return start(a.launch);
    auto at = std::find(a.windows.begin(), a.windows.end(), front);
    HWND w;
    if (at == a.windows.end()) {
        // The one used last is the highest.
        w = a.windows.front();
        for (HWND h = GetTopWindow(nullptr); h; h = GetWindow(h, GW_HWNDNEXT))
            if (std::find(a.windows.begin(), a.windows.end(), h) != a.windows.end() && !IsIconic(h)) { w = h; break; }
    } else if (a.windows.size() == 1) {
        ShowWindowAsync(front, SW_MINIMIZE);
        return;
    } else {
        w = ++at == a.windows.end() ? a.windows.front() : *at;
    }
    bring(w);
}
void start(const std::wstring& launch) { ShellExecuteW(nullptr, L"open", launch.c_str(), nullptr, nullptr, SW_SHOWNORMAL); }
void closeApp(const App& a) {
    for (HWND w : a.windows) PostMessageW(w, WM_CLOSE, 0, 0);
}
void bring(HWND w) {
    if (IsIconic(w)) ShowWindowAsync(w, SW_RESTORE);
    // Windows only lets the one in front decide who comes next, or whoever made the last input. A key
    // without meaning is one.
    INPUT i[2]{};
    for (auto& n : i) n.type = INPUT_KEYBOARD, n.ki.wVk = 0xE8, n.ki.dwExtraInfo = 0x57474C53;
    i[1].ki.dwFlags = KEYEVENTF_KEYUP;
    if (!SetForegroundWindow(w) || GetForegroundWindow() != w) {
        SendInput(2, i, sizeof(INPUT));
        if (!SetForegroundWindow(w)) SwitchToThisWindow(w, TRUE);
    }
}
