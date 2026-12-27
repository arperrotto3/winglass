#include "files.h"
#include <algorithm>
#include <memory>
#include <mutex>
#include <shlobj.h>
#include <thread>

namespace {
struct Entry { std::wstring name, plain; unsigned dir; ULONGLONG when; };
struct List { std::vector<std::wstring> dirs; std::vector<Entry> files; };
std::mutex lock;
std::shared_ptr<List> list;
bool busy;
ULONGLONG done;
const size_t MOST = 150000;

void walk(List& l, const std::wstring& dir, int depth) {
    if (depth > 12 || l.files.size() >= MOST) return;
    WIN32_FIND_DATAW d;
    HANDLE h = FindFirstFileExW((dir + L"\\*").c_str(), FindExInfoBasic, &d, FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
    if (h == INVALID_HANDLE_VALUE) return;
    unsigned at = (unsigned)l.dirs.size();
    l.dirs.push_back(dir);
    std::vector<std::wstring> below;
    do {
        std::wstring n = d.cFileName;
        if (n == L"." || n == L".." || d.dwFileAttributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)) continue;
        bool folder = d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY;
        // A link to another folder could lead round in circles. The folders of OneDrive are something else.
        if (d.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT && (d.dwReserved0 == IO_REPARSE_TAG_MOUNT_POINT || d.dwReserved0 == IO_REPARSE_TAG_SYMLINK)) continue;
        l.files.push_back({n, lower(n), at, (ULONGLONG)d.ftLastWriteTime.dwHighDateTime << 32 | d.ftLastWriteTime.dwLowDateTime});
        // Thousands of files nobody looks for by name.
        if (folder && n[0] != L'.' && n != L"node_modules" && n != L"__pycache__") below.push_back(n);
    } while (l.files.size() < MOST && FindNextFileW(h, &d));
    FindClose(h);
    for (auto& n : below) walk(l, dir + L"\\" + n, depth + 1);
}
}

void readFiles(HWND tell, UINT message) {
    {
        std::lock_guard<std::mutex> g(lock);
        if (busy || (list && GetTickCount64() - done < 120000)) return;
        busy = true;
    }
    std::thread([=] {
        SetThreadPriority(GetCurrentThread(), THREAD_MODE_BACKGROUND_BEGIN); // also for the disk
        auto l = std::make_shared<List>();
        std::vector<std::wstring> roots;
        for (const KNOWNFOLDERID* id : {&FOLDERID_Desktop, &FOLDERID_Documents, &FOLDERID_Downloads, &FOLDERID_Pictures, &FOLDERID_Videos, &FOLDERID_Music, &FOLDERID_SkyDrive}) {
            wchar_t* p = nullptr;
            if (SUCCEEDED(SHGetKnownFolderPath(*id, KF_FLAG_DONT_VERIFY, nullptr, &p))) roots.push_back(p);
            CoTaskMemFree(p);
        }
        // With OneDrive, Documents may be a part of it.
        std::sort(roots.begin(), roots.end(), [](auto& a, auto& b) { return a.size() < b.size(); });
        for (size_t i = 0; i < roots.size(); i++)
            if (std::none_of(roots.begin(), roots.begin() + i, [&](auto& o) { return lower(roots[i] + L"\\").find(lower(o + L"\\")) == 0; })) walk(*l, roots[i], 0);
        {
            std::lock_guard<std::mutex> g(lock);
            list = l;
            busy = false;
            done = GetTickCount64();
        }
        PostMessageW(tell, message, 2, 0);
    }).detach();
}
std::vector<FileHit> findFiles(const std::wstring& q, size_t most) {
    std::shared_ptr<List> l;
    {
        std::lock_guard<std::mutex> g(lock);
        l = list;
    }
    std::vector<FileHit> out;
    if (!l || q.size() < 2) return out;
    struct Hit { int rank; const Entry* e; };
    std::vector<Hit> hits;
    for (auto& e : l->files) {
        size_t at = e.plain.find(q);
        if (at == std::wstring::npos) continue;
        hits.push_back({at == 0 ? 2 : iswalnum(e.plain[at - 1]) ? 0 : 1, &e});
    }
    size_t n = std::min(most, hits.size());
    // Better matches first, and of equal ones what was changed last.
    std::partial_sort(hits.begin(), hits.begin() + n, hits.end(), [](const Hit& a, const Hit& b) { return a.rank != b.rank ? a.rank > b.rank : a.e->when > b.e->when; });
    for (size_t i = 0; i < n; i++) out.push_back({hits[i].e->name, l->dirs[hits[i].e->dir] + L"\\" + hits[i].e->name});
    return out;
}
