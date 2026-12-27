#include "apps.h"
#include <algorithm>
#include <dwmapi.h>
#include <propkey.h>
#include <propsys.h>
#include <shlobj.h>
#include <shobjidl.h>

static const PROPERTYKEY APP_ID = {{0x9F4C2855, 0x9F79, 0x4B39, {0xA8, 0xD0, 0xE1, 0xD4, 0x2D, 0xE1, 0xD5, 0xF3}}, 5};

static std::wstring lower(std::wstring s) {
    if (!s.empty()) CharLowerBuffW(&s[0], (DWORD)s.size());
    return s;
}
static std::wstring stem(const std::wstring& path) {
    size_t a = path.find_last_of(L"\\/");
    std::wstring n = a == std::wstring::npos ? path : path.substr(a + 1);
    size_t dot = n.find_last_of(L'.');
    return dot == std::wstring::npos ? n : n.substr(0, dot);
}
static std::wstring programOf(HWND w) {
    DWORD pid = 0;
    GetWindowThreadProcessId(w, &pid);
    HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!p) return L"";
    wchar_t b[1024];
    DWORD n = 1024;
    BOOL ok = QueryFullProcessImageNameW(p, 0, b, &n);
    CloseHandle(p);
    return ok ? std::wstring(b, n) : L"";
}
static std::wstring appIdOf(HWND w) {
    Com<IPropertyStore> s;
    if (FAILED(SHGetPropertyStoreForWindow(w, __uuidof(IPropertyStore), s.pv()))) return L"";
    PROPVARIANT v;
    PropVariantInit(&v);
    std::wstring id;
    if (SUCCEEDED(s->GetValue(APP_ID, &v)) && v.vt == VT_LPWSTR && v.pwszVal) id = v.pwszVal;
    PropVariantClear(&v);
    return id;
}

// `what` is a path or a shell:AppsFolder address.
static Com<IWICBitmap> iconOf(IWICImagingFactory* wic, const std::wstring& what, int px) {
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

std::vector<App> pinnedApps(IWICImagingFactory* wic, int px) {
    std::vector<App> all;
    wchar_t* roaming = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &roaming))) return all;
    std::wstring dir = std::wstring(roaming) + L"\\Microsoft\\Internet Explorer\\Quick Launch\\User Pinned\\TaskBar\\";
    CoTaskMemFree(roaming);
    WIN32_FIND_DATAW d;
    HANDLE h = FindFirstFileW((dir + L"*.lnk").c_str(), &d);
    if (h == INVALID_HANDLE_VALUE) return all;
    do {
        std::wstring link = dir + d.cFileName;
        Com<IShellLinkW> l;
        Com<IPersistFile> f;
        wchar_t target[MAX_PATH] = L"";
        if (SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, __uuidof(IShellLinkW), l.pv())) &&
            SUCCEEDED(l->QueryInterface(__uuidof(IPersistFile), f.pv())) && SUCCEEDED(f->Load(link.c_str(), STGM_READ)))
            l->GetPath(target, MAX_PATH, nullptr, 0);
        if (!*target) {
            // The pin of File Explorer names no program.
            GetWindowsDirectoryW(target, MAX_PATH);
            lstrcatW(target, L"\\explorer.exe");
        }
        App a;
        a.key = lower(target);
        a.name = stem(d.cFileName);
        a.launch = link;
        a.pinned = true;
        a.icon = iconOf(wic, target, px);
        if (!a.icon) a.icon = iconOf(wic, link, px);
        a.size.to = 1;
        if (std::none_of(all.begin(), all.end(), [&](const App& o) { return o.key == a.key; })) all.push_back(std::move(a));
    } while (FindNextFileW(h, &d));
    FindClose(h);
    return all;
}

static bool belongsOnBar(HWND w, HWND self) {
    if (w == self || !IsWindowVisible(w)) return false;
    LONG_PTR ex = GetWindowLongPtrW(w, GWL_EXSTYLE);
    if (ex & WS_EX_TOOLWINDOW) return false;
    if (!(ex & WS_EX_APPWINDOW) && (GetWindow(w, GW_OWNER) || ex & WS_EX_NOACTIVATE)) return false;
    // Hidden by Windows: a suspended Store app, or one on another desktop.
    DWORD cloaked = 0;
    DwmGetWindowAttribute(w, DWMWA_CLOAKED, &cloaked, sizeof cloaked);
    return !cloaked && GetWindowTextLengthW(w) > 0;
}

bool refreshApps(std::vector<App>& apps, HWND self, IWICImagingFactory* wic, int px) {
    struct Ctx { HWND self; std::vector<HWND> found; } ctx{self, {}};
    EnumWindows([](HWND w, LPARAM l) -> BOOL {
        auto& c = *reinterpret_cast<Ctx*>(l);
        if (belongsOnBar(w, c.self)) c.found.push_back(w);
        return TRUE;
    }, reinterpret_cast<LPARAM>(&ctx));

    std::vector<std::vector<HWND>> before;
    for (auto& a : apps) {
        before.push_back(std::move(a.windows));
        a.windows.clear();
    }
    size_t known = apps.size();
    for (HWND w : ctx.found) {
        std::wstring path = programOf(w), key = lower(path), launch = path;
        if (key.empty()) continue; // a program we may not ask about
        if (stem(key) == L"applicationframehost") {
            std::wstring id = appIdOf(w);
            if (id.empty()) continue;
            key = lower(id);
            launch = L"shell:AppsFolder\\" + id;
        }
        auto it = std::find_if(apps.begin(), apps.end(), [&](const App& a) { return a.key == key; });
        if (it == apps.end()) {
            App a;
            a.key = key;
            a.launch = launch;
            wchar_t t[128] = L"";
            GetWindowTextW(w, t, 128);
            a.name = launch == path ? stem(path) : t;
            a.icon = iconOf(wic, launch, px);
            apps.push_back(std::move(a));
            it = apps.end() - 1;
        }
        it->windows.push_back(w);
    }
    bool changed = apps.size() != known;
    for (size_t i = 0; i < apps.size(); i++) {
        App& a = apps[i];
        // The order of windows changes with every click; which ones there are does not.
        std::sort(a.windows.begin(), a.windows.end());
        if (i < known && before[i] != a.windows) changed = true;
        if (i < known && before[i].empty() && !a.windows.empty()) a.hop.to = 0;
        a.gone = !a.pinned && a.windows.empty();
        a.size.to = a.gone ? 0.f : 1.f;
    }
    return changed;
}

void showApp(App& a, HWND front) {
    if (a.windows.empty()) return startApp(a);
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
    if (IsIconic(w)) ShowWindowAsync(w, SW_RESTORE);
    SetForegroundWindow(w);
}
void startApp(const App& a) { ShellExecuteW(nullptr, L"open", a.launch.c_str(), nullptr, nullptr, SW_SHOWNORMAL); }
void closeApp(const App& a) {
    for (HWND w : a.windows) PostMessageW(w, WM_CLOSE, 0, 0);
}
