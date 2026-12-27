#include "links.h"
#include "common.h"
#include <algorithm>
#include <wlanapi.h>

namespace {
struct Wlan {
    HANDLE h = nullptr;
    GUID card{};
    bool ok = false;
    Wlan() {
        DWORD v;
        WLAN_INTERFACE_INFO_LIST* l = nullptr;
        if (WlanOpenHandle(2, nullptr, &v, &h)) return;
        if (!WlanEnumInterfaces(h, nullptr, &l) && l && l->dwNumberOfItems) {
            card = l->InterfaceInfo[0].InterfaceGuid;
            for (DWORD i = 0; i < l->dwNumberOfItems; i++) if (l->InterfaceInfo[i].isState == wlan_interface_state_connected) card = l->InterfaceInfo[i].InterfaceGuid;
            ok = true;
        }
        if (l) WlanFreeMemory(l);
    }
    ~Wlan() { if (h) WlanCloseHandle(h, nullptr); }
};
std::wstring wide(const DOT11_SSID& s) {
    std::wstring w(32, 0);
    w.resize(MultiByteToWideChar(CP_UTF8, 0, (const char*)s.ucSSID, (int)std::min<ULONG>(s.uSSIDLength, 32), &w[0], 32));
    return w;
}
std::wstring safe(const std::wstring& t) {
    std::wstring o;
    for (wchar_t c : t) {
        if (c == L'&') o += L"&amp;";
        else if (c == L'<') o += L"&lt;";
        else if (c == L'>') o += L"&gt;";
        else if (c == L'"') o += L"&quot;";
        else o += c;
    }
    return o;
}
}
bool Net::simple() const {
    return !secured || kind == DOT11_AUTH_ALGO_RSNA_PSK || kind == DOT11_AUTH_ALGO_WPA_PSK || kind == 9 /* WPA3 */;
}
Nets readNets(bool scan) {
    Nets out;
    Wlan w;
    if (!w.ok) return out;
    if (scan) WlanScan(w.h, &w.card, nullptr, nullptr, nullptr), Sleep(2500);
    WLAN_AVAILABLE_NETWORK_LIST* l = nullptr;
    DWORD r = WlanGetAvailableNetworkList(w.h, &w.card, 0, nullptr, &l);
    out.denied = r == ERROR_ACCESS_DENIED;
    if (r || !l) return out;
    for (DWORD i = 0; i < l->dwNumberOfItems; i++) {
        auto& a = l->Network[i];
        Net n;
        n.name = wide(a.dot11Ssid);
        n.profile = a.strProfileName;
        n.signal = (int)a.wlanSignalQuality;
        n.secured = a.bSecurityEnabled;
        n.kind = a.dot11DefaultAuthAlgorithm;
        n.connected = a.dwFlags & 1; // connected right now
        if (n.name.empty()) continue;
        // One with a profile and one without are the same network.
        auto it = std::find_if(out.list.begin(), out.list.end(), [&](const Net& o) { return o.name == n.name; });
        if (it == out.list.end()) out.list.push_back(n);
        else {
            it->connected |= n.connected;
            it->signal = std::max(it->signal, n.signal);
            if (it->profile.empty()) it->profile = n.profile;
        }
    }
    WlanFreeMemory(l);
    std::stable_sort(out.list.begin(), out.list.end(), [](const Net& a, const Net& b) { return a.connected != b.connected ? a.connected : a.signal > b.signal; });
    return out;
}
void leaveNet() {
    Wlan w;
    if (w.ok) WlanDisconnect(w.h, &w.card, nullptr);
}
std::wstring joinNet(const Net& n, const std::wstring& password) {
    Wlan w;
    if (!w.ok) return L"No Wi-Fi card found";
    std::wstring profile = n.profile;
    bool made = false;
    if (profile.empty() || !password.empty()) {
        std::wstring name = safe(n.name), auth = !n.secured ? L"open" : n.kind == 9 ? L"WPA3SAE" : n.kind == DOT11_AUTH_ALGO_WPA_PSK ? L"WPAPSK" : L"WPA2PSK";
        std::wstring x = L"<?xml version=\"1.0\"?><WLANProfile xmlns=\"http://www.microsoft.com/networking/WLAN/profile/v1\"><name>" + name + L"</name><SSIDConfig><SSID><name>" + name +
                         L"</name></SSID></SSIDConfig><connectionType>ESS</connectionType><connectionMode>auto</connectionMode><MSM><security><authEncryption><authentication>" + auth +
                         L"</authentication><encryption>" + (n.secured ? L"AES" : L"none") + L"</encryption><useOneX>false</useOneX></authEncryption>";
        if (n.secured) x += L"<sharedKey><keyType>passPhrase</keyType><protected>false</protected><keyMaterial>" + safe(password) + L"</keyMaterial></sharedKey>";
        x += L"</security></MSM></WLANProfile>";
        DWORD why = 0, r = WlanSetProfile(w.h, &w.card, 0, x.c_str(), nullptr, TRUE, nullptr, &why);
        if (r == ERROR_ACCESS_DENIED) r = WlanSetProfile(w.h, &w.card, WLAN_PROFILE_USER, x.c_str(), nullptr, TRUE, nullptr, &why);
        SecureZeroMemory(&x[0], x.size() * 2);
        if (r) return r == ERROR_BAD_PROFILE ? L"That password cannot be right" : L"Windows did not accept this network";
        profile = n.name;
        made = true;
    }
    WLAN_CONNECTION_PARAMETERS c{};
    c.wlanConnectionMode = wlan_connection_mode_profile;
    c.strProfile = profile.c_str();
    c.dot11BssType = dot11_BSS_type_any;
    if (WlanConnect(w.h, &w.card, &c, nullptr)) return L"Could not connect";
    for (int i = 0; i < 60; i++) {
        Sleep(250);
        WLAN_CONNECTION_ATTRIBUTES* a = nullptr;
        DWORD size = 0;
        bool there = !WlanQueryInterface(w.h, &w.card, wlan_intf_opcode_current_connection, nullptr, &size, (void**)&a, nullptr) && a && a->isState == wlan_interface_state_connected &&
                     wide(a->wlanAssociationAttributes.dot11Ssid) == n.name;
        if (a) WlanFreeMemory(a);
        if (there) return L"";
    }
    // A wrong password must not be tried again and again.
    if (made && n.profile.empty()) WlanDeleteProfile(w.h, &w.card, profile.c_str(), nullptr);
    return made && n.secured ? L"Could not connect. Check the password" : L"Could not connect";
}
