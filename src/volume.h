#pragma once
#include <string>
#include <vector>
// Adds to the volume of Windows and tells what it is now. False without a sound device.
bool changeVolume(float by, float& level, bool& muted);
void setVolume(float level);
void toggleMute();
struct SoundOutput { std::wstring id, name; bool current; };
std::vector<SoundOutput> soundOutputs();
void setSoundOutput(const std::wstring& id);
