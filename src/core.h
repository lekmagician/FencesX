// Pure helpers (no Win32), unit-tested in tests/core_test.cpp.
#pragma once
#include <algorithm>
#include <array>
#include <cwchar>
#include <cwctype>
#include <string>
#include <vector>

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

// ---------- updater helpers ----------

// Value of the first string field `key` at or after `from` in a JSON text; `at` gets the position after it.
// shortcut: no \uXXXX unescaping, fine for GitHub tag names and asset URLs.
inline std::string JsonString(const std::string& j, const std::string& key, size_t from = 0, size_t* at = nullptr) {
    size_t p = j.find("\"" + key + "\"", from);
    if (p == std::string::npos) return "";
    p = j.find(':', p + key.size() + 2);
    if (p == std::string::npos) return "";
    p = j.find_first_not_of(" \t\r\n", p + 1);
    if (p == std::string::npos || j[p] != '"') return "";
    std::string v;
    for (++p; p < j.size() && j[p] != '"'; ++p) {
        if (j[p] == '\\' && p + 1 < j.size()) ++p;
        v += j[p];
    }
    if (at) *at = p;
    return v;
}

// URL of the release asset whose file name is `name`, or "".
inline std::string AssetUrl(const std::string& j, const std::string& name) {
    size_t at = 0;
    for (;;) {
        std::string u = JsonString(j, "browser_download_url", at, &at);
        if (u.empty()) return "";
        if (u.size() > name.size() && u.compare(u.size() - name.size() - 1, std::string::npos, "/" + name) == 0) return u;
    }
}

// True if version tag `a` (e.g. "v1.2.10") is newer than `b`.
inline bool IsNewerVersion(const std::string& a, const std::string& b) {
    auto parse = [](const std::string& s) {
        int v[3] = {0, 0, 0}, i = 0;
        for (char c : s) {
            if (c >= '0' && c <= '9') v[i] = v[i] * 10 + (c - '0');
            else if (c == '.' && ++i == 3) break;
        }
        return std::array<int, 3>{v[0], v[1], v[2]};
    };
    return parse(a) > parse(b);
}

// ---------- custom icon order (file names joined by '|', which a file name can't contain) ----------

inline std::vector<std::wstring> SplitOrder(const std::wstring& s) {
    std::vector<std::wstring> v;
    size_t a = 0;
    while (a < s.size()) {
        size_t b = s.find(L'|', a);
        if (b == std::wstring::npos) b = s.size();
        if (b > a) v.push_back(s.substr(a, b - a));
        a = b + 1;
    }
    return v;
}

inline std::wstring JoinOrder(const std::vector<std::wstring>& v) {
    std::wstring s;
    for (auto& n : v) s += (s.empty() ? L"" : L"|") + n;
    return s;
}

// Moves the elements at positions `picked` so that they sit, in their current order, starting at
// position `to` of the result (clamped to the end).
template <class T> void MoveItems(std::vector<T>& v, std::vector<size_t> picked, size_t to) {
    std::sort(picked.begin(), picked.end());
    picked.erase(std::unique(picked.begin(), picked.end()), picked.end());
    std::vector<T> moved, rest;
    size_t k = 0;
    for (size_t i = 0; i < v.size(); ++i) {
        if (k < picked.size() && picked[k] == i) moved.push_back(v[i]), ++k;
        else rest.push_back(v[i]);
    }
    to = std::min(to, rest.size());
    rest.insert(rest.begin() + to, moved.begin(), moved.end());
    v = rest;
}
