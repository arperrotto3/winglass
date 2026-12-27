#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#include <initguid.h>
#include <windows.h>
#include <time.h>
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

struct Rgb { float r, g, b; };
std::wstring dataFile(const wchar_t* name); // in %LOCALAPPDATA%\WinGlass
int readInt(const wchar_t* key, int fallback);
void writeInt(const wchar_t* key, int value);
std::wstring lower(std::wstring s);
