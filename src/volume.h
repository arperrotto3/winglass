#pragma once
// Adds to the volume of Windows and tells what it is now. False without a sound device.
bool changeVolume(float by, float& level, bool& muted);
