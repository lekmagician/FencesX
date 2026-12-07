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
    std::puts("core_test: ok");
}
