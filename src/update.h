// New versions, from the releases of this project on GitHub. Nothing is installed without a click.
#pragma once
#include "common.h"
struct Update {
    enum { None, Looking, Newest, Ready, Fetching, Fetched, Failed } state = None;
    std::wstring version, why;
};
Update updateState();
void lookForUpdate(HWND tell, UINT message);
void fetchUpdate(HWND tell, UINT message);
// Last thing this program does: put the new file in place, start it, and go back if it does not come up.
void handOver();
void cleanUpdate(); // the file of the version before
void sayReady();    // to the version before, which is watching
