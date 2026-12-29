#include "apps.h"
#include <algorithm>
#include <appmodel.h>
#include <cstdio>
#include <map>
#include <thread>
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

// ---- icons

// Windows hands out icons with their edges in one of two notations, and does not say which. Taken for
// the wrong one, every soft edge glows. A colour brighter than its own opacity gives the first one away.
static bool tidy(std::vector<BYTE>& p, UINT w, UINT h, float& filled) {
    bool raw = false, any = false;
    UINT l = w, r = 0, t = h, b = 0;
    for (size_t i = 0; i < p.size(); i += 4) {
        BYTE a = p[i + 3];
        any |= a != 0;
        raw |= p[i] > a || p[i + 1] > a || p[i + 2] > a;
        if (a > 8) {
            UINT x = (UINT)(i / 4 % w), y = (UINT)(i / 4 / w);
            l = std::min(l, x), r = std::max(r, x), t = std::min(t, y), b = std::max(b, y);
        }
    }
    if (!any) return false;
    if (raw) for (size_t i = 0; i < p.size(); i += 4) for (int c = 0; c < 3; c++) p[i + c] = (BYTE)((p[i + c] * p[i + 3] + 127) / 255);
    filled = r >= l ? std::max((float)(r - l + 1) / w, (float)(b - t + 1) / h) : 0;
    return true;
}
static Com<IWICBitmap> shellIcon(IWICImagingFactory* wic, IShellItemImageFactory* f, int px, float& filled) {
    Com<IWICBitmap> raw, out;
    HBITMAP h = nullptr;
    UINT w = 0, n = 0;
    if (FAILED(f->GetImage({px, px}, SIIGBF_ICONONLY, &h)) || !h) return out;
    wic->CreateBitmapFromHBITMAP(h, nullptr, WICBitmapUseAlpha, raw.put());
    DeleteObject(h);
    if (!raw || FAILED(raw->GetSize(&w, &n)) || !w || !n) return out;
    std::vector<BYTE> p((size_t)w * n * 4);
    if (FAILED(raw->CopyPixels(nullptr, w * 4, (UINT)p.size(), p.data())) || !tidy(p, w, n, filled)) return out;
    wic->CreateBitmapFromMemory(w, n, GUID_WICPixelFormat32bppPBGRA, w * 4, (UINT)p.size(), p.data(), out.put());
    return out;
}
// `what` is a path or a shell:AppsFolder address. The largest picture there is, brought down to a size
// that is enough for every scale; drawing takes care of the rest.
Com<IWICBitmap> loadIcon(IWICImagingFactory* wic, const std::wstring& what) {
    const UINT ENOUGH = 128;
    Com<IWICBitmap> out;
    Com<IShellItemImageFactory> f;
    if (SUCCEEDED(SHCreateItemFromParsingName(what.c_str(), nullptr, __uuidof(IShellItemImageFactory), f.pv()))) {
        float filled = 0;
        out = shellIcon(wic, f.p, 256, filled);
        // An old program has no large icon. Windows then puts the small one into the middle of nothing.
        if (out && filled < .45f) {
            if (auto small_ = shellIcon(wic, f.p, 48, filled)) out = small_;
        }
    }
    if (!out) {
        SHFILEINFOW i{};
        Com<IWICBitmap> raw;
        Com<IWICFormatConverter> c;
        if (SHGetFileInfoW(what.c_str(), 0, &i, sizeof i, SHGFI_ICON | SHGFI_LARGEICON) && i.hIcon) {
            if (SUCCEEDED(wic->CreateBitmapFromHICON(i.hIcon, raw.put())) && SUCCEEDED(wic->CreateFormatConverter(c.put())) &&
                SUCCEEDED(c->Initialize(raw.p, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)))
                wic->CreateBitmapFromSource(c.p, WICBitmapCacheOnLoad, out.put());
            DestroyIcon(i.hIcon);
        }
    }
    UINT w = 0, h = 0;
    if (out) out->GetSize(&w, &h);
    if (w > ENOUGH) {
        Com<IWICBitmapScaler> s;
        Com<IWICBitmap> less;
        if (SUCCEEDED(wic->CreateBitmapScaler(s.put())) && SUCCEEDED(s->Initialize(out.p, ENOUGH, ENOUGH * h / w, WICBitmapInterpolationModeFant)) &&
            SUCCEEDED(wic->CreateBitmapFromSource(s.p, WICBitmapCacheOnLoad, less.put()))) out = less;
    }
    return out;
}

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

static bool isApp(HWND w) {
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
        if (isApp(w)) reinterpret_cast<std::vector<HWND>*>(l)->push_back(w);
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

void start(const std::wstring& launch) {
    AllowSetForegroundWindow(ASFW_ANY); // the new program may come to the front
    // Windows can take half a second for this, and nothing would move meanwhile.
    std::thread([launch] {
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        SHELLEXECUTEINFOW i{};
        i.cbSize = sizeof i;
        i.fMask = SEE_MASK_NOASYNC;
        i.lpFile = launch.c_str();
        i.nShow = SW_SHOWNORMAL;
        ShellExecuteExW(&i);
        CoUninitialize();
    }).detach();
}
void bring(const Open& o) {
    if (IsIconic(o.window)) {
        ShowWindow(o.window, SW_RESTORE);
        if (IsIconic(o.window)) {
            // It runs as administrator and does not listen to us. Started again, Task Manager shows the one there is.
            if (stem(o.key) == L"taskmgr") return start(L"taskmgr.exe");
            SwitchToThisWindow(o.window, TRUE);
        }
    }
    SetForegroundWindow(o.window);
}
