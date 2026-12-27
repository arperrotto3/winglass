#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#include <initguid.h>
#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <knownfolders.h>
#include <string>
#include <vector>
#include "spring.h"

// The smallest COM pointer that does the job.
template <class T> struct Com {
    T* p = nullptr;
    Com() = default;
    Com(const Com& o) : p(o.p) { if (p) p->AddRef(); }
    Com(Com&& o) noexcept : p(o.p) { o.p = nullptr; }
    Com& operator=(Com o) noexcept { T* t = p; p = o.p; o.p = t; return *this; }
    ~Com() { reset(); }
    void reset() { if (p) { p->Release(); p = nullptr; } }
    T* operator->() const { return p; }
    explicit operator bool() const { return p != nullptr; }
    T** put() { reset(); return &p; }
    void** pv() { return reinterpret_cast<void**>(put()); }
};

struct Settings {
    bool replace = false; // hide the Windows taskbar
    int glass = 0;        // 0 frosted, 1 clear, 2 Windows 11 material
};
std::wstring settingsFile();
int readInt(const wchar_t* key, int fallback);
void writeInt(const wchar_t* key, int value);
