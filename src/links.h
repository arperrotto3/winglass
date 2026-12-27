// The networks in reach and the Bluetooth devices this PC knows. All of this takes a while, so it is
// only called on another thread.
#pragma once
#include <string>
#include <vector>
struct Net {
    std::wstring name, profile; // the profile is what Windows remembers about it
    int signal = 0;             // per cent
    int kind = 0;               // how it is secured, as Windows numbers it
    bool secured = false, connected = false;
    bool simple() const;        // open, or with a password; anything else is for the settings of Windows
};
struct Nets {
    bool denied = false; // Windows only shows networks to programs that may know the location
    std::vector<Net> list;
};
Nets readNets(bool scan);
std::wstring joinNet(const Net& n, const std::wstring& password); // empty if it worked, or else why not
void leaveNet();

struct BlueDevice {
    std::wstring name, box; // the box is the same for all parts of one device
    unsigned long long address = 0;
    bool connected = false, sound = false;
};
bool readRadios(int& wifi, int& bluetooth); // -1: there is none
void switchRadio(bool bluetooth, bool on);
std::vector<BlueDevice> readBlue();
std::wstring linkBlue(const BlueDevice& d, bool on);
