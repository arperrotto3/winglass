// Bluetooth devices, and the switches of Wi-Fi and Bluetooth. Only the SDK of Microsoft can talk to
// them; without it they are simply not shown.
#include "links.h"
#include "common.h"
#include <algorithm>
#if __has_include(<winrt/Windows.Devices.Radios.h>)
#include <winrt/Windows.Devices.Bluetooth.h>
#include <winrt/Windows.Devices.Enumeration.h>
#include <winrt/Windows.Devices.Radios.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <bluetoothapis.h>
#include <devicetopology.h>
#include <mmdeviceapi.h>
#include <propsys.h>
#pragma comment(lib, "windowsapp")
#pragma comment(lib, "bthprops")
using namespace winrt::Windows::Devices;
using namespace winrt::Windows::Devices::Radios;

bool readRadios(int& wifi, int& bluetooth) {
    wifi = bluetooth = -1;
    try {
        for (auto r : Radio::GetRadiosAsync().get()) {
            int on = r.State() == RadioState::On;
            if (r.State() == RadioState::Disabled) continue; // by a switch or an administrator
            if (r.Kind() == RadioKind::WiFi) wifi = std::max(wifi, on);
            if (r.Kind() == RadioKind::Bluetooth) bluetooth = std::max(bluetooth, on);
        }
        return true;
    } catch (...) {
        return false;
    }
}
void switchRadio(bool bluetooth, bool on) {
    try {
        if (Radio::RequestAccessAsync().get() != RadioAccessStatus::Allowed) return;
        for (auto r : Radio::GetRadiosAsync().get())
            if (r.Kind() == (bluetooth ? RadioKind::Bluetooth : RadioKind::WiFi)) r.SetStateAsync(on ? RadioState::On : RadioState::Off).get();
    } catch (...) {
    }
}

// What a driver for Bluetooth sound can be told. Laid out here, because the header for it needs a kit of its own.
struct KsAsk { GUID set; ULONG id, flags; };
struct __declspec(uuid("28F54685-06FD-11D2-B27A-00A0C9223196")) KsControl : IUnknown {
    virtual HRESULT STDMETHODCALLTYPE KsProperty(KsAsk*, ULONG, void*, ULONG, ULONG*) = 0;
    virtual HRESULT STDMETHODCALLTYPE KsMethod(void*, ULONG, void*, ULONG, ULONG*) = 0;
    virtual HRESULT STDMETHODCALLTYPE KsEvent(void*, ULONG, void*, ULONG, ULONG*) = 0;
};
static const GUID SOUND = {0x7fa06c40, 0xb8f6, 0x4c7e, {0x85, 0x56, 0xe8, 0xc3, 0x3a, 0x12, 0xe5, 0x4d}}; // 0 connects, 1 disconnects
static const PROPERTYKEY BOX = {{0x8c7ed206, 0x3f8a, 0x4827, {0xb3, 0xab, 0xae, 0x9e, 0x1f, 0xae, 0xfc, 0x6c}}, 2};

// Calls `f` for every sound device of a box, also for the ones that are not connected.
template <class F> static void eachSound(const std::wstring& box, F f) {
    Com<IMMDeviceEnumerator> all;
    Com<IMMDeviceCollection> list;
    UINT n = 0;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), all.pv())) ||
        FAILED(all->EnumAudioEndpoints(eAll, DEVICE_STATE_ACTIVE | DEVICE_STATE_UNPLUGGED, list.put())) || FAILED(list->GetCount(&n))) return;
    for (UINT i = 0; i < n; i++) {
        Com<IMMDevice> d, up;
        Com<IPropertyStore> s;
        PROPVARIANT v;
        PropVariantInit(&v);
        if (FAILED(list->Item(i, d.put())) || FAILED(d->OpenPropertyStore(STGM_READ, s.put())) || FAILED(s->GetValue(BOX, &v)) || v.vt != VT_CLSID) continue;
        wchar_t t[64] = L"";
        StringFromGUID2(*v.puuid, t, 64);
        PropVariantClear(&v);
        if (lower(t) != box) continue;
        // From the end that plays to the driver behind it.
        Com<IDeviceTopology> top;
        Com<IConnector> c;
        Com<KsControl> ks;
        wchar_t* id = nullptr;
        if (SUCCEEDED(d->Activate(__uuidof(IDeviceTopology), CLSCTX_ALL, nullptr, top.pv())) && SUCCEEDED(top->GetConnector(0, c.put())) && SUCCEEDED(c->GetDeviceIdConnectedTo(&id)) &&
            SUCCEEDED(all->GetDevice(id, up.put())) && SUCCEEDED(up->Activate(__uuidof(KsControl), CLSCTX_ALL, nullptr, ks.pv()))) f(ks.p);
        CoTaskMemFree(id);
    }
}
std::vector<BlueDevice> readBlue() {
    std::vector<BlueDevice> out;
    try {
        const winrt::hstring want[] = {L"System.Devices.Aep.IsConnected", L"System.Devices.Aep.DeviceAddress", L"System.Devices.Aep.ContainerId"};
        auto ask = winrt::single_threaded_vector<winrt::hstring>({want[0], want[1], want[2]});
        for (auto& sel : {Bluetooth::BluetoothDevice::GetDeviceSelectorFromPairingState(true), Bluetooth::BluetoothLEDevice::GetDeviceSelectorFromPairingState(true)})
            for (auto d : Enumeration::DeviceInformation::FindAllAsync(sel, ask, Enumeration::DeviceInformationKind::AssociationEndpoint).get()) {
                BlueDevice b;
                b.name = d.Name();
                auto p = d.Properties();
                if (auto v = p.TryLookup(want[0])) b.connected = winrt::unbox_value_or<bool>(v, false);
                if (auto v = p.TryLookup(want[1]))
                    for (wchar_t c : winrt::unbox_value_or<winrt::hstring>(v, L"")) {
                        int x = c >= L'0' && c <= L'9' ? c - L'0' : c >= L'a' && c <= L'f' ? c - L'a' + 10 : c >= L'A' && c <= L'F' ? c - L'A' + 10 : -1;
                        if (x >= 0) b.address = b.address << 4 | x;
                    }
                if (auto v = p.TryLookup(want[2])) {
                    wchar_t t[64] = L"";
                    GUID g = winrt::unbox_value_or<winrt::guid>(v, winrt::guid{});
                    StringFromGUID2(g, t, 64);
                    b.box = lower(t);
                }
                if (b.name.empty()) continue;
                // Many devices speak both kinds of Bluetooth.
                auto it = std::find_if(out.begin(), out.end(), [&](const BlueDevice& o) { return o.name == b.name && (o.address == b.address || (!b.box.empty() && o.box == b.box)); });
                if (it != out.end()) it->connected |= b.connected;
                else out.push_back(b);
            }
    } catch (...) {
    }
    for (auto& b : out) if (!b.box.empty()) eachSound(b.box, [&](KsControl*) { b.sound = true; });
    std::stable_sort(out.begin(), out.end(), [](const BlueDevice& a, const BlueDevice& b) { return a.connected != b.connected ? a.connected : lower(a.name) < lower(b.name); });
    return out;
}
static bool connectedNow(const BlueDevice& d) {
    for (auto& b : readBlue()) if (b.name == d.name && b.address == d.address) return b.connected;
    return false;
}
std::wstring linkBlue(const BlueDevice& d, bool on) {
    if (on && !d.sound) return L"Turn it on or press a button on it. It connects by itself";
    if (d.sound)
        eachSound(d.box, [&](KsControl* ks) {
            KsAsk a{SOUND, on ? 0ul : 1ul, 1 /* get */};
            ULONG n = 0;
            ks->KsProperty(&a, sizeof a, nullptr, 0, &n);
        });
    else {
        BLUETOOTH_FIND_RADIO_PARAMS p{sizeof p};
        HANDLE r = nullptr;
        if (HBLUETOOTH_RADIO_FIND f = BluetoothFindFirstRadio(&p, &r)) {
            unsigned long long address = d.address;
            DWORD n = 0;
            DeviceIoControl(r, 0x41000c /* disconnect */, &address, sizeof address, nullptr, 0, &n, nullptr);
            CloseHandle(r);
            BluetoothFindRadioClose(f);
        }
    }
    for (int i = 0; i < 16; i++) {
        Sleep(500);
        if (connectedNow(d) == on) return L"";
    }
    return on ? L"No answer. Is it turned on and close by?" : L"It did not let go. Try the settings of Windows";
}
#else
bool readRadios(int& wifi, int& bluetooth) {
    wifi = bluetooth = -1;
    return false;
}
void switchRadio(bool, bool) {}
std::vector<BlueDevice> readBlue() { return {}; }
std::wstring linkBlue(const BlueDevice&, bool) { return L"Not in this build"; }
#endif
