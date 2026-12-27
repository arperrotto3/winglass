#include "volume.h"
#include "common.h"
#include <algorithm>
#include <mmdeviceapi.h>
#include <endpointvolume.h>
#include <propsys.h>

static const PROPERTYKEY NAME = {{0xa45c254e, 0xdf1c, 0x4efd, {0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0}}, 14};

static Com<IMMDeviceEnumerator> devices() {
    Com<IMMDeviceEnumerator> all;
    CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), all.pv());
    return all;
}
static Com<IAudioEndpointVolume> endpoint() {
    // Asked for anew each time: headphones come and go.
    Com<IAudioEndpointVolume> v;
    Com<IMMDevice> device;
    auto all = devices();
    if (all && SUCCEEDED(all->GetDefaultAudioEndpoint(eRender, eConsole, device.put()))) device->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr, v.pv());
    return v;
}
bool changeVolume(float by, float& level, bool& muted) {
    BOOL quiet = FALSE;
    auto v = endpoint();
    if (!v || FAILED(v->GetMasterVolumeLevelScalar(&level))) return false;
    if (by != 0) {
        level = std::clamp(level + by, 0.f, 1.f);
        v->SetMasterVolumeLevelScalar(level, nullptr);
        if (by > 0) v->SetMute(FALSE, nullptr);
    }
    v->GetMute(&quiet);
    muted = quiet;
    return true;
}
void setVolume(float level) {
    if (auto v = endpoint()) v->SetMasterVolumeLevelScalar(std::clamp(level, 0.f, 1.f), nullptr), v->SetMute(FALSE, nullptr);
}
void toggleMute() {
    BOOL quiet = FALSE;
    if (auto v = endpoint()) v->GetMute(&quiet), v->SetMute(!quiet, nullptr);
}
std::vector<SoundOutput> soundOutputs() {
    std::vector<SoundOutput> out;
    auto all = devices();
    Com<IMMDeviceCollection> list;
    Com<IMMDevice> d;
    UINT n = 0;
    if (!all) return out;
    auto idOf = [](IMMDevice* m) {
        wchar_t* t = nullptr;
        std::wstring s;
        if (SUCCEEDED(m->GetId(&t)) && t) s = t;
        CoTaskMemFree(t);
        return s;
    };
    std::wstring now;
    if (SUCCEEDED(all->GetDefaultAudioEndpoint(eRender, eConsole, d.put()))) now = idOf(d.p);
    if (FAILED(all->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, list.put())) || FAILED(list->GetCount(&n))) return out;
    for (UINT i = 0; i < n; i++) {
        Com<IPropertyStore> s;
        PROPVARIANT v;
        PropVariantInit(&v);
        if (FAILED(list->Item(i, d.put()))) continue;
        SoundOutput o{idOf(d.p), L"?", false};
        o.current = o.id == now;
        if (SUCCEEDED(d->OpenPropertyStore(STGM_READ, s.put())) && SUCCEEDED(s->GetValue(NAME, &v)) && v.vt == VT_LPWSTR && v.pwszVal) o.name = v.pwszVal;
        PropVariantClear(&v);
        out.push_back(o);
    }
    return out;
}

// What the sound settings of Windows use themselves. Microsoft does not document it, but it has been
// the same since Windows 7. Only the last but one function is needed; the others keep its place.
struct IPolicyConfig : IUnknown {
    virtual HRESULT STDMETHODCALLTYPE a() = 0;
    virtual HRESULT STDMETHODCALLTYPE b() = 0;
    virtual HRESULT STDMETHODCALLTYPE c() = 0;
    virtual HRESULT STDMETHODCALLTYPE d() = 0;
    virtual HRESULT STDMETHODCALLTYPE e() = 0;
    virtual HRESULT STDMETHODCALLTYPE f() = 0;
    virtual HRESULT STDMETHODCALLTYPE g() = 0;
    virtual HRESULT STDMETHODCALLTYPE h() = 0;
    virtual HRESULT STDMETHODCALLTYPE i() = 0;
    virtual HRESULT STDMETHODCALLTYPE j() = 0;
    virtual HRESULT STDMETHODCALLTYPE SetDefaultEndpoint(PCWSTR id, ERole role) = 0;
};
void setSoundOutput(const std::wstring& id) {
    static const GUID CLASS = {0x870af99c, 0x171d, 0x4f9e, {0xaf, 0x0d, 0xe6, 0x3d, 0xf4, 0x0c, 0x2b, 0xc9}};
    static const GUID FACE = {0xf8679f50, 0x850a, 0x41cf, {0x9c, 0x72, 0x43, 0x0f, 0x29, 0x02, 0x90, 0xc8}};
    Com<IPolicyConfig> p;
    if (FAILED(CoCreateInstance(CLASS, nullptr, CLSCTX_ALL, FACE, p.pv()))) return;
    for (ERole r : {eConsole, eMultimedia, eCommunications}) p->SetDefaultEndpoint(id.c_str(), r);
}
