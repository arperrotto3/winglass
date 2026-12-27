// How busy the PC is, and how much of the Claude plan is used.
#pragma once
#include "common.h"
struct Readings {
    float cpu = 0, ram = 0, gpu = -1, gpuTemp = -1; // per cent and degrees; below 0: not known
    float five = -1, week = -1;                     // per cent of the Claude limits
    long long seen = 0;                             // when Claude wrote them down, in seconds since 1970
};
void startSensing(HWND tell, UINT message); // a new reading every two seconds, on a thread of its own
void sensePc(bool on); // the processor and graphics card are only asked while somebody looks
Readings lastReading();
int probe(const wchar_t* file);
