// Pure helpers (no Win32), unit-tested in tests/core_test.cpp.
#pragma once
#include <algorithm>
#include <cwchar>
#include <cwctype>
#include <string>

// Makes a fence title safe to use as a folder name.
inline std::wstring SanitizeName(std::wstring s) {
    for (auto& c : s)
        if (c < 32 || std::wcschr(L"\\/:*?\"<>|", c)) c = L'_';
    while (!s.empty() && (s.back() == L' ' || s.back() == L'.')) s.pop_back();
    return s.empty() ? L"Cerca" : s;
}

inline std::wstring ParentDir(const std::wstring& path) {
    auto p = path.find_last_of(L"\\/");
    return p == std::wstring::npos ? L"" : path.substr(0, p);
}

// Case-insensitive folder comparison that ignores trailing slashes.
inline bool SameFolder(std::wstring a, std::wstring b) {
    auto trim = [](std::wstring& s) { while (!s.empty() && (s.back() == L'\\' || s.back() == L'/')) s.pop_back(); };
    trim(a); trim(b);
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i)
        if (std::towlower(a[i]) != std::towlower(b[i])) return false;
    return true;
}

struct Grid { int cols, x0; };

inline Grid MakeGrid(int width, int pad, int cellW) {
    int avail = width - 2 * pad;
    int cols = std::max(1, avail / cellW);
    return {cols, pad + std::max(0, (avail - cols * cellW) / 2)};
}

// Index of the item under (x, y) in client coords, or -1. `top` is where the first row starts.
inline int CellAt(const Grid& g, int x, int y, int top, int scroll, int cellW, int cellH, int count) {
    if (x < g.x0 || y < top) return -1;
    int c = (x - g.x0) / cellW, r = (y - top + scroll) / cellH;
    if (c >= g.cols) return -1;
    int i = r * g.cols + c;
    return i < count ? i : -1;
}

inline int ContentHeight(const Grid& g, int count, int cellH, int pad) {
    return (count + g.cols - 1) / g.cols * cellH + 2 * pad;
}
