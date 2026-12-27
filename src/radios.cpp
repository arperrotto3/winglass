// Wi-Fi and Bluetooth, on and off. Only the SDK of Microsoft can talk to them; without it they are
// simply not shown.
#include "common.h"
#include <algorithm>
#if __has_include(<winrt/Windows.Devices.Radios.h>)
#include <winrt/Windows.Devices.Radios.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#pragma comment(lib, "windowsapp")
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
#else
bool readRadios(int& wifi, int& bluetooth) {
    wifi = bluetooth = -1;
    return false;
}
void switchRadio(bool, bool) {}
#endif
