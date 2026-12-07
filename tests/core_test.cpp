#include "../src/core.h"
#include <cassert>
#include <cstdio>

int main() {
    assert(SanitizeName(L"a/b:c?") == L"a_b_c_");
    assert(SanitizeName(L"  ..") == L"Cerca");
    assert(SanitizeName(L"Jogos.") == L"Jogos");
    assert(SanitizeName(L"") == L"Cerca");
    assert(ParentDir(L"C:\\x\\file.txt") == L"C:\\x");
    assert(SameFolder(L"C:\\Users\\A\\", L"c:\\users\\a"));
    assert(!SameFolder(L"C:\\a", L"C:\\ab"));

    Grid g = MakeGrid(300, 6, 84);  // 288 avail -> 3 cols, centred
    assert(g.cols == 3 && g.x0 == 6 + (288 - 252) / 2);
    assert(MakeGrid(50, 6, 84).cols == 1);
    // 5 items, rows start at y=34, cells 84x80
    assert(CellAt(g, g.x0 + 1, 35, 34, 0, 84, 80, 5) == 0);
    assert(CellAt(g, g.x0 + 84 * 2 + 1, 35, 34, 0, 84, 80, 5) == 2);
    assert(CellAt(g, g.x0 + 84 + 1, 34 + 80 + 1, 34, 0, 84, 80, 5) == 4);
    assert(CellAt(g, g.x0 + 84 * 2 + 1, 34 + 80 + 1, 34, 0, 84, 80, 5) == -1);  // past last item
    assert(CellAt(g, g.x0 + 1, 35, 34, 80, 84, 80, 5) == 3);                    // scrolled one row
    assert(CellAt(g, g.x0 - 1, 35, 34, 0, 84, 80, 5) == -1);
    assert(ContentHeight(g, 5, 80, 6) == 2 * 80 + 12);

    std::string j = R"({"tag_name": "v1.2.0","assets":[{"browser_download_url":"https://x/FencesX.exe"},)"
                    R"({"browser_download_url":"https://x/FencesX-Setup.exe"}]})";
    assert(JsonString(j, "tag_name") == "v1.2.0");
    assert(JsonString(j, "missing").empty());
    assert(AssetUrl(j, "FencesX-Setup.exe") == "https://x/FencesX-Setup.exe");
    assert(AssetUrl(j, "FencesX.exe") == "https://x/FencesX.exe");
    assert(AssetUrl(j, "Other.exe").empty());
    assert(JsonString(R"({"a":"q\"x"})", "a") == "q\"x");
    assert(IsNewerVersion("v1.2.0", "1.1.9"));
    assert(IsNewerVersion("v1.10.0", "1.9.0"));
    assert(!IsNewerVersion("v1.0.0", "1.0.0"));
    assert(!IsNewerVersion("v0.9.9", "1.0.0"));

    assert((SplitOrder(L"a.lnk|b c.txt||d") == std::vector<std::wstring>{L"a.lnk", L"b c.txt", L"d"}));
    assert(SplitOrder(L"").empty());
    assert(JoinOrder({L"a", L"b"}) == L"a|b");
    std::vector<int> v{0, 1, 2, 3, 4};
    MoveItems(v, {0}, 3);  // drop first icon onto the 4th cell
    assert((v == std::vector<int>{1, 2, 3, 0, 4}));
    v = {0, 1, 2, 3, 4};
    MoveItems(v, {4}, 0);
    assert((v == std::vector<int>{4, 0, 1, 2, 3}));
    v = {0, 1, 2, 3, 4};
    MoveItems(v, {1, 3}, 99);  // past the end: append
    assert((v == std::vector<int>{0, 2, 4, 1, 3}));
    std::puts("core_test: ok");
}
