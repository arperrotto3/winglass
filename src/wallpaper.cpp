#include "wallpaper.h"
#include <algorithm>

// Windows keeps a copy of whatever is shown now, also for slide shows.
static std::wstring current() {
    wchar_t p[MAX_PATH] = L"";
    if (GetEnvironmentVariableW(L"APPDATA", p, MAX_PATH)) {
        std::wstring f = std::wstring(p) + L"\\Microsoft\\Windows\\Themes\\TranscodedWallpaper";
        if (GetFileAttributesW(f.c_str()) != INVALID_FILE_ATTRIBUTES) return f;
    }
    *p = 0;
    SystemParametersInfoW(SPI_GETDESKWALLPAPER, MAX_PATH, p, 0);
    return p;
}
bool wallpaperChanged() {
    static std::wstring was;
    static ULONGLONG when;
    std::wstring f = current();
    WIN32_FILE_ATTRIBUTE_DATA d{};
    GetFileAttributesExW(f.c_str(), GetFileExInfoStandard, &d);
    ULONGLONG t = (ULONGLONG)d.ftLastWriteTime.dwHighDateTime << 32 | d.ftLastWriteTime.dwLowDateTime;
    bool changed = f != was || t != when;
    was = f;
    when = t;
    return changed;
}
Palette wallpaperColours(IWICImagingFactory* wic) {
    Palette out;
    const UINT N = 48;
    BYTE px[N * N * 4];
    Com<IWICBitmapDecoder> d;
    Com<IWICBitmapFrameDecode> f;
    Com<IWICBitmapScaler> s;
    Com<IWICFormatConverter> c;
    std::wstring file = current();
    if (file.empty() || FAILED(wic->CreateDecoderFromFilename(file.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, d.put())) ||
        FAILED(d->GetFrame(0, f.put())) || FAILED(wic->CreateBitmapScaler(s.put())) || FAILED(s->Initialize(f.p, N, N, WICBitmapInterpolationModeFant)) ||
        FAILED(wic->CreateFormatConverter(c.put())) ||
        FAILED(c->Initialize(s.p, GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)) ||
        FAILED(c->CopyPixels(nullptr, N * 4, sizeof px, px))) return out;
    // Colours vote for their hue, the vivid ones louder.
    float votes[12]{};
    Rgb sum[12]{}, all{};
    for (UINT i = 0; i < N * N; i++) {
        float b = px[i * 4] / 255.f, g = px[i * 4 + 1] / 255.f, r = px[i * 4 + 2] / 255.f;
        all.r += r, all.g += g, all.b += b;
        float hi = std::max({r, g, b}), lo = std::min({r, g, b}), span = hi - lo;
        if (span < .08f) continue;
        float h = hi == r ? (g - b) / span : hi == g ? 2 + (b - r) / span : 4 + (r - g) / span;
        int k = (int)((h < 0 ? h + 6 : h) * 2) % 12;
        float w = span * hi;
        votes[k] += w;
        sum[k].r += r * w, sum[k].g += g * w, sum[k].b += b * w;
    }
    int best = (int)(std::max_element(votes, votes + 12) - votes);
    float n = N * N;
    all = {all.r / n, all.g / n, all.b / n};
    float light = std::max(.05f, .3f * all.r + .59f * all.g + .11f * all.b), k = std::min(1.f, .15f / light);
    out.tint = {all.r * k, all.g * k, all.b * k};
    if (votes[best] > n * .01f) {
        Rgb a{sum[best].r / votes[best], sum[best].g / votes[best], sum[best].b / votes[best]};
        float up = 1 / std::max({a.r, a.g, a.b, .1f});
        // Half way to white, so it stays readable on dark glass.
        auto soft = [&](float v) { return .4f + .6f * std::min(1.f, v * up); };
        out.accent = {soft(a.r), soft(a.g), soft(a.b)};
    }
    return out;
}
