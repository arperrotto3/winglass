// Hiding the Windows taskbar, and making sure that it always comes back.
#pragma once
#include "common.h"
void hideTaskbar();
void restoreTaskbar();
void startWatcher();       // a second copy that restores the taskbar if this one dies
void watch(DWORD pid);     // what that copy does
