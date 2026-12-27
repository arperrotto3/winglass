// Finding files by name. The names of your own folders are read into memory while a search is open;
// nothing is written down, and no file is opened.
#pragma once
#include "common.h"
struct FileHit { std::wstring name, path; };
void readFiles(HWND tell, UINT message); // on a thread of its own; does nothing if it was done a moment ago
std::vector<FileHit> findFiles(const std::wstring& lowerQuery, size_t most);
