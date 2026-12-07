// FencesX: lightweight desktop fences for Windows.
// Pure Win32, fully event driven: no polling timers, so idle CPU is 0%.
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <winhttp.h>
#include <d2d1.h>
#include <dwmapi.h>
#include <dwrite.h>
#include <wincodec.h>

#include <string>
#include <vector>

#include "core.h"
#include "version.h"

namespace {

const wchar_t kAppName[] = L"FencesX";
const wchar_t kFenceClass[] = L"FencesX.Fence";
const wchar_t kTrayClass[] = L"FencesX.Tray";
const wchar_t kRunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
const UINT WM_TRAY = WM_APP + 1, WM_SHELLCHANGE = WM_APP + 2, WM_ENDRENAME = WM_APP + 3, WM_UPDATE = WM_APP + 4;
const wchar_t kReleaseApi[] = L"https://api.github.com/repos/lekmagician/FencesX/releases/latest";
const char kDownloadPrefix[] = "https://github.com/lekmagician/FencesX/releases/download/";
const char kSetupName[] = "FencesX-Setup.exe";
const UINT kCheckDelayMs = 30 * 1000, kCheckEveryMs = 24 * 60 * 60 * 1000;

struct Item {
    std::wstring path, name, file;  // file = name on disk, used for the saved order
    int icon = 0;
    bool dir = false;
    ID2D1Bitmap* bmp = nullptr;  // cached icon for this fence's render target
};

struct Tab {
    std::wstring title, folder;
    std::vector<std::wstring> order;
};

struct Fence {
    HWND hwnd = nullptr, edit = nullptr;
    // The active tab lives in title/folder/order; a second tab, if any, waits in `other`.
    std::wstring title, folder;
    Tab other;
    bool twoTabs = false;
    int activeIdx = 0;  // which tab (0 = left, 1 = right) is the active one
    RECT rc{};
    bool collapsed = false;
    ID2D1HwndRenderTarget* rt = nullptr;
    int expandedH = 0, scroll = 0, hover = -1;
    ULONG notify = 0;
    std::vector<Item> items;
    std::vector<std::wstring> order;  // file names in the user's order
};

HINSTANCE g_inst;
HWND g_tray;
HICON g_icon, g_iconSm;
HIMAGELIST g_iml;
HFONT g_bold;  // rename box
ID2D1Factory* g_d2d;
IDWriteFactory* g_dw;
IWICImagingFactory* g_wic;
IDWriteTextFormat *g_tfTitle, *g_tfItem, *g_tfHint;
bool g_dwmRound = false;
int g_dpi = 96, g_iconSz = 32;
UINT g_taskbarCreated;
bool g_visible = true;
std::wstring g_root, g_ini;
std::vector<Fence*> g_fences;
std::string g_updTag, g_updUrl;  // set when a newer release is available
bool g_manualCheck = false, g_downloading = false;

int S(int v) { return MulDiv(v, g_dpi, 96); }
int TH() { return S(34); }
int PAD() { return S(6); }
int CW() { return S(84); }
int CH() { return g_iconSz + S(48); }

Fence* FromHwnd(HWND h) { return reinterpret_cast<Fence*>(GetWindowLongPtrW(h, GWLP_USERDATA)); }

std::wstring KnownFolder(REFKNOWNFOLDERID id) {
    PWSTR p = nullptr;
    std::wstring r;
    if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &p))) r = p;
    CoTaskMemFree(p);
    return r;
}

// ---------- persistence (INI in %APPDATA%\FencesX) ----------

void Save() {
    std::wstring tmp = g_ini + L".tmp";
    HANDLE h = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;
    DWORD n;
    WriteFile(h, "\xFF\xFE", 2, &n, nullptr);  // UTF-16 BOM so the profile API writes Unicode
    CloseHandle(h);
    auto put = [&](const std::wstring& sec, const wchar_t* key, const std::wstring& v) {
        WritePrivateProfileStringW(sec.c_str(), key, v.c_str(), tmp.c_str());
    };
    put(L"General", L"Count", std::to_wstring(g_fences.size()));
    for (size_t i = 0; i < g_fences.size(); ++i) {
        Fence* f = g_fences[i];
        if (f->hwnd) GetWindowRect(f->hwnd, &f->rc);
        if (!f->collapsed) f->expandedH = f->rc.bottom - f->rc.top;
        std::wstring s = L"Fence" + std::to_wstring(i);
        Tab cur{f->title, f->folder, f->order};
        const Tab& t0 = f->activeIdx == 0 ? cur : f->other;
        const Tab& t1 = f->activeIdx == 0 ? f->other : cur;
        put(s, L"Title", t0.title);
        put(s, L"Folder", t0.folder);
        put(s, L"Order", JoinOrder(t0.order));
        put(s, L"Title2", f->twoTabs ? t1.title : L"");
        put(s, L"Folder2", f->twoTabs ? t1.folder : L"");
        put(s, L"Order2", f->twoTabs ? JoinOrder(t1.order) : L"");
        put(s, L"ActiveTab", std::to_wstring(f->twoTabs ? f->activeIdx : 0));
        put(s, L"X", std::to_wstring(f->rc.left));
        put(s, L"Y", std::to_wstring(f->rc.top));
        put(s, L"W", std::to_wstring(f->rc.right - f->rc.left));
        put(s, L"H", std::to_wstring(f->expandedH));
        put(s, L"Collapsed", f->collapsed ? L"1" : L"0");
    }
    WritePrivateProfileStringW(nullptr, nullptr, nullptr, tmp.c_str());  // flush
    MoveFileExW(tmp.c_str(), g_ini.c_str(), MOVEFILE_REPLACE_EXISTING);   // atomic replace: no half-written layout
}

std::wstring UniqueFolder(const std::wstring& title) {
    std::wstring base = g_root + L"\\" + SanitizeName(title);
    for (int n = 1; n < 1000; ++n) {
        std::wstring p = n == 1 ? base : base + L" (" + std::to_wstring(n) + L")";
        if (CreateDirectoryW(p.c_str(), nullptr)) return p;
        if (GetLastError() != ERROR_ALREADY_EXISTS) break;
    }
    return base;
}

bool IsManaged(const Fence* f) { return SameFolder(ParentDir(f->folder), g_root); }

// ---------- files ----------

bool MoveFiles(HWND owner, const std::vector<std::wstring>& src, const std::wstring& dst) {
    std::wstring from;
    for (auto& s : src)
        if (!SameFolder(ParentDir(s), dst)) from += s + L'\0';
    if (from.empty()) return true;
    from += L'\0';
    std::wstring to = dst + L'\0';
    SHFILEOPSTRUCTW op{};
    op.hwnd = owner;
    op.wFunc = FO_MOVE;
    op.pFrom = from.c_str();
    op.pTo = to.c_str();
    op.fFlags = FOF_ALLOWUNDO | FOF_RENAMEONCOLLISION | FOF_NOCONFIRMMKDIR;  // never overwrites, Ctrl+Z works
    return SHFileOperationW(&op) == 0 && !op.fAnyOperationsAborted;
}

RECT CellRect(Fence* f, const Grid& g, int i) {
    int x = g.x0 + (i % g.cols) * CW(), y = TH() + PAD() + (i / g.cols) * CH() - f->scroll;
    return {x, y, x + CW(), y + CH()};
}

Grid GridOf(Fence* f) {
    RECT c;
    GetClientRect(f->hwnd, &c);
    return MakeGrid(c.right, PAD(), CW());
}

void ClampScroll(Fence* f) {
    RECT c;
    GetClientRect(f->hwnd, &c);
    int maxS = std::max(0, ContentHeight(GridOf(f), (int)f->items.size(), CH(), PAD()) - (int)(c.bottom - TH()));
    f->scroll = std::clamp(f->scroll, 0, maxS);
}

int HitItem(Fence* f, POINT p) {
    if (f->collapsed) return -1;
    return CellAt(GridOf(f), p.x, p.y, TH() + PAD(), f->scroll, CW(), CH(), (int)f->items.size());
}

template <class T> void SafeRelease(T*& p);
void Reload(Fence* f) {
    for (auto& it : f->items) SafeRelease(it.bmp);
    f->items.clear();
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileExW((f->folder + L"\\*").c_str(), FindExInfoBasic, &fd, FindExSearchNameMatch, nullptr,
                                FIND_FIRST_EX_LARGE_FETCH);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
            if (fd.dwFileAttributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)) continue;
            Item it;
            it.path = f->folder + L"\\" + fd.cFileName;
            it.file = fd.cFileName;
            SHFILEINFOW sfi{};
            SHGetFileInfoW(it.path.c_str(), 0, &sfi, sizeof sfi, SHGFI_SYSICONINDEX | SHGFI_DISPLAYNAME | SHGFI_LARGEICON);
            it.name = sfi.szDisplayName[0] ? sfi.szDisplayName : fd.cFileName;
            it.icon = sfi.iIcon;
            it.dir = fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY;
            f->items.push_back(it);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    std::sort(f->items.begin(), f->items.end(), [](const Item& a, const Item& b) {
        return a.dir != b.dir ? a.dir : StrCmpLogicalW(a.name.c_str(), b.name.c_str()) < 0;
    });
    // then the user's order; new items keep the default order after the known ones
    auto rank = [&](const Item& it) {
        for (size_t i = 0; i < f->order.size(); ++i)
            if (!_wcsicmp(f->order[i].c_str(), it.file.c_str())) return i;
        return f->order.size();
    };
    std::stable_sort(f->items.begin(), f->items.end(), [&](const Item& a, const Item& b) { return rank(a) < rank(b); });
    f->order.clear();
    for (auto& it : f->items) f->order.push_back(it.file);
    f->hover = -1;
    ClampScroll(f);
    InvalidateRect(f->hwnd, nullptr, FALSE);
}

// Shell change notifications instead of polling: Windows tells us when the folder changes.
void Watch(Fence* f) {
    if (f->notify) SHChangeNotifyDeregister(f->notify);
    f->notify = 0;
    PIDLIST_ABSOLUTE pidl = ILCreateFromPathW(f->folder.c_str());
    if (!pidl) return;
    SHChangeNotifyEntry e{pidl, FALSE};
    f->notify = SHChangeNotifyRegister(f->hwnd, SHCNRF_ShellLevel | SHCNRF_InterruptLevel,
                                       SHCNE_CREATE | SHCNE_DELETE | SHCNE_MKDIR | SHCNE_RMDIR | SHCNE_RENAMEITEM |
                                           SHCNE_RENAMEFOLDER | SHCNE_UPDATEDIR | SHCNE_UPDATEITEM | SHCNE_ATTRIBUTES,
                                       WM_SHELLCHANGE, 1, &e);
    ILFree(pidl);
}

// Real shell drag & drop: items can go to the desktop, Explorer or another fence.
void DragItem(Fence* f, int i) {
    PIDLIST_ABSOLUTE pidl = ILCreateFromPathW(f->items[i].path.c_str());
    if (!pidl) return;
    PIDLIST_ABSOLUTE parent = ILClone(pidl);
    ILRemoveLastID(parent);
    PCUITEMID_CHILD child = reinterpret_cast<PCUITEMID_CHILD>(ILFindLastID(pidl));
    IDataObject* obj = nullptr;
    if (SUCCEEDED(SHCreateDataObject(parent, 1, &child, nullptr, IID_PPV_ARGS(&obj)))) {
        DWORD effect = 0;
        SHDoDragDrop(f->hwnd, obj, nullptr, DROPEFFECT_MOVE | DROPEFFECT_COPY | DROPEFFECT_LINK, &effect);
        obj->Release();
    }
    ILFree(parent);
    ILFree(pidl);
}

// ---------- fence windows ----------

void ApplyGlass(HWND h);
void UpdateShape(Fence* f);

void CreateFenceWindow(Fence* f) {
    RECT r = f->rc;
    f->hwnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_ACCEPTFILES, kFenceClass, f->title.c_str(),
                              WS_POPUP | WS_CLIPCHILDREN, r.left, r.top, r.right - r.left, r.bottom - r.top,
                              FindWindowW(L"Progman", nullptr),  // owned by the desktop: stays put on Win+D
                              nullptr, g_inst, f);
    if (!f->hwnd) return;
    ApplyGlass(f->hwnd);
    UpdateShape(f);
    DragAcceptFiles(f->hwnd, TRUE);
    Watch(f);
    Reload(f);
    if (g_visible) ShowWindow(f->hwnd, SW_SHOWNOACTIVATE);
}

void StartRename(Fence* f);

Fence* NewFence(POINT at, bool rename) {
    auto* f = new Fence;
    f->title = L"Nova cerca";
    f->folder = UniqueFolder(f->title);
    int w = S(360), h = S(240);
    f->rc = {at.x - w / 2, at.y - S(14), at.x + w / 2, at.y - S(14) + h};
    f->expandedH = h;
    g_fences.push_back(f);
    CreateFenceWindow(f);
    Save();
    if (rename && f->hwnd) StartRename(f);
    return f;
}

void ToggleCollapse(Fence* f) {
    RECT r;
    GetWindowRect(f->hwnd, &r);
    if (!f->collapsed) {
        f->expandedH = r.bottom - r.top;
        f->collapsed = true;
        r.bottom = r.top + TH();
    } else {
        f->collapsed = false;
        r.bottom = r.top + std::max(f->expandedH, TH() + S(60));
    }
    SetWindowPos(f->hwnd, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOZORDER | SWP_NOACTIVATE);
    Save();
}

// Asks what to do with the active tab's items before it goes away. False = user cancelled.
bool ReleaseFolder(Fence* f, const wchar_t* what) {
    if (!IsManaged(f) || f->items.empty()) {
        std::wstring q = std::wstring(L"Remover ") + what + L" \"" + f->title + L"\"?" +
                         (IsManaged(f) ? L"" : L"\n\nOs arquivos da pasta exibida não são alterados.");
        if (MessageBoxW(f->hwnd, q.c_str(), kAppName, MB_YESNO | MB_ICONQUESTION) != IDYES) return false;
    } else {
        std::wstring q = L"Mover os itens de \"" + f->title +
                         L"\" de volta para a Área de Trabalho?\n\n"
                         L"Sim: move os itens para a Área de Trabalho.\n"
                         L"Não: os itens ficam na pasta.";
        int r = MessageBoxW(f->hwnd, q.c_str(), kAppName, MB_YESNOCANCEL | MB_ICONQUESTION);
        if (r == IDCANCEL) return false;
        if (r == IDYES) {
            std::vector<std::wstring> v;
            for (auto& it : f->items) v.push_back(it.path);
            if (!MoveFiles(f->hwnd, v, KnownFolder(FOLDERID_Desktop))) return false;
        }
    }
    if (IsManaged(f)) RemoveDirectoryW(f->folder.c_str());  // only succeeds if empty
    return true;
}

void SwitchTab(Fence* f) {
    std::swap(f->title, f->other.title);
    std::swap(f->folder, f->other.folder);
    std::swap(f->order, f->other.order);
    f->activeIdx ^= 1;
    f->scroll = 0;
    SetWindowTextW(f->hwnd, f->title.c_str());
    Watch(f);
    Reload(f);
}

void AddTab(Fence* f) {
    if (f->twoTabs) return;
    f->twoTabs = true;
    f->other = {L"Nova aba", UniqueFolder(L"Nova aba"), {}};
    SwitchTab(f);  // new tab sits on the right and becomes active
    Save();
    StartRename(f);
}

// Removes the active tab; the other one stays as the fence's only tab.
void RemoveTab(Fence* f) {
    if (!f->twoTabs || !ReleaseFolder(f, L"a aba")) return;
    SwitchTab(f);
    f->twoTabs = false;
    f->activeIdx = 0;
    f->other = {};
    Save();
}

void DeleteFence(Fence* f) {
    if (!ReleaseFolder(f, L"a cerca")) return;
    if (f->twoTabs) {  // the second tab's items get the same question
        SwitchTab(f);
        f->twoTabs = false;
        if (!ReleaseFolder(f, L"a aba")) {
            f->activeIdx = 0;
            f->other = {};
            Save();
            return;
        }
    }
    if (f->notify) SHChangeNotifyDeregister(f->notify);
    f->notify = 0;
    HWND h = f->hwnd;
    g_fences.erase(std::find(g_fences.begin(), g_fences.end(), f));
    DestroyWindow(h);
    delete f;
    Save();
}

// Header rect of tab k (0 = left, 1 = right), or of the only tab. The chevron keeps the right corner.
RECT TabRect(Fence* f, int k) {
    RECT c;
    GetClientRect(f->hwnd, &c);
    int l = S(6), r = c.right - S(34);
    if (!f->twoTabs) return {S(34), 0, r, TH()};
    int mid = (l + r) / 2;
    return k == 0 ? RECT{l, 0, mid, TH()} : RECT{mid, 0, r, TH()};
}

int TabAt(Fence* f, POINT p) {
    if (!f->twoTabs || p.y >= TH()) return -1;
    for (int k = 0; k < 2; ++k) {
        RECT r = TabRect(f, k);
        if (PtInRect(&r, p)) return k;
    }
    return -1;
}

// Title-bar collapse chevron.
RECT CollapseRect(HWND h) {
    RECT c;
    GetClientRect(h, &c);
    return {c.right - S(30), 0, c.right - S(6), TH()};
}

LRESULT CALLBACK EditProc(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR ref) {
    HWND fence = reinterpret_cast<HWND>(ref);
    if (m == WM_KEYDOWN && (w == VK_RETURN || w == VK_ESCAPE)) {
        PostMessageW(fence, WM_ENDRENAME, w == VK_RETURN, 0);
        return 0;
    }
    if (m == WM_CHAR && (w == VK_RETURN || w == VK_ESCAPE)) return 0;  // no beep
    if (m == WM_KILLFOCUS) PostMessageW(fence, WM_ENDRENAME, 1, 0);
    if (m == WM_NCDESTROY) RemoveWindowSubclass(h, EditProc, 0);
    return DefSubclassProc(h, m, w, l);
}

// The editor is its own small popup (not a child): the fence is pinned to the bottom of the
// z-order and drawn with alpha, which a child EDIT control can't take part in.
void StartRename(Fence* f) {
    if (f->edit) return;
    RECT r = TabRect(f, f->activeIdx);
    MapWindowPoints(f->hwnd, nullptr, reinterpret_cast<POINT*>(&r), 2);
    f->edit = CreateWindowExW(WS_EX_TOOLWINDOW, L"EDIT", f->title.c_str(), WS_POPUP | WS_BORDER | ES_CENTER | ES_AUTOHSCROLL,
                              r.left + S(4), r.top + S(6), (r.right - r.left) - S(8), TH() - S(12), f->hwnd, nullptr,
                              g_inst, nullptr);
    if (!f->edit) return;
    SendMessageW(f->edit, WM_SETFONT, (WPARAM)g_bold, TRUE);
    SetWindowSubclass(f->edit, EditProc, 0, (DWORD_PTR)f->hwnd);
    ShowWindow(f->edit, SW_SHOW);
    SetForegroundWindow(f->edit);
    SetFocus(f->edit);
    SendMessageW(f->edit, EM_SETSEL, 0, -1);
    InvalidateRect(f->hwnd, nullptr, FALSE);
}

void EndRename(Fence* f, bool commit) {
    if (!f->edit) return;
    HWND e = f->edit;
    f->edit = nullptr;
    if (commit) {
        wchar_t buf[256];
        GetWindowTextW(e, buf, 256);
        if (*buf) {
            f->title = buf;
            SetWindowTextW(f->hwnd, buf);
            Save();
        }
    }
    DestroyWindow(e);
    InvalidateRect(f->hwnd, nullptr, FALSE);
}

// ---------- glass look: Direct2D with alpha over a blurred (acrylic) desktop ----------

template <class T> void SafeRelease(T*& p) {
    if (p) p->Release();
    p = nullptr;
}

int Radius() { return g_dwmRound ? S(8) : S(14); }  // Windows 11 rounds the window (and its blur) itself

void ReleaseTarget(Fence* f) {
    for (auto& it : f->items) SafeRelease(it.bmp);
    SafeRelease(f->rt);
}

void ApplyGlass(HWND h) {
    MARGINS m{-1, -1, -1, -1};
    DwmExtendFrameIntoClientArea(h, &m);
    BOOL dark = TRUE;
    DwmSetWindowAttribute(h, 20 /*DWMWA_USE_IMMERSIVE_DARK_MODE*/, &dark, sizeof dark);
    int corner = 2 /*DWMWCP_ROUND*/;
    g_dwmRound = SUCCEEDED(DwmSetWindowAttribute(h, 33 /*DWMWA_WINDOW_CORNER_PREFERENCE*/, &corner, sizeof corner));
    // Undocumented but stable since Windows 10 1803; unlike DWM backdrops it stays blurred when the window is inactive.
    struct AccentPolicy { int state, flags; DWORD color; int anim; };
    struct CompositionData { int attr; void* data; SIZE_T size; };
    using SetWCA = BOOL(WINAPI*)(HWND, CompositionData*);
    static auto set = (SetWCA)GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetWindowCompositionAttribute");
    if (set) {
        AccentPolicy a{4 /*ACCENT_ENABLE_ACRYLICBLURBEHIND*/, 2, 0x99202020 /*AABBGGRR: Windows 11 dark acrylic tint*/, 0};
        CompositionData d{19 /*WCA_ACCENT_POLICY*/, &a, sizeof a};
        set(h, &d);
    }
}

void UpdateShape(Fence* f) {
    if (g_dwmRound) return;
    RECT c;
    GetClientRect(f->hwnd, &c);
    int d = 2 * Radius();
    SetWindowRgn(f->hwnd, CreateRoundRectRgn(0, 0, c.right + 1, c.bottom + 1, d, d), TRUE);
}

ID2D1Bitmap* IconBitmap(ID2D1RenderTarget* rt, int index) {
    HICON hi = ImageList_GetIcon(g_iml, index, ILD_NORMAL);
    if (!hi) return nullptr;
    IWICBitmap* wb = nullptr;
    IWICFormatConverter* cv = nullptr;
    ID2D1Bitmap* b = nullptr;
    if (SUCCEEDED(g_wic->CreateBitmapFromHICON(hi, &wb)) && SUCCEEDED(g_wic->CreateFormatConverter(&cv)) &&
        SUCCEEDED(cv->Initialize(wb, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0,
                                 WICBitmapPaletteTypeCustom)))
        rt->CreateBitmapFromWicBitmap(cv, nullptr, &b);
    SafeRelease(cv);
    SafeRelease(wb);
    DestroyIcon(hi);
    return b;
}

D2D1_RECT_F RF(const RECT& r) { return D2D1::RectF((float)r.left, (float)r.top, (float)r.right, (float)r.bottom); }

// White text with a soft dark shadow so it reads on any wallpaper.
void GlassText(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* br, const std::wstring& s, IDWriteTextFormat* fmt,
               D2D1_RECT_F r, float alpha = 1.f) {
    br->SetColor(D2D1::ColorF(0, 0, 0, 0.35f * alpha));
    rt->DrawText(s.c_str(), (UINT32)s.size(), fmt, D2D1::RectF(r.left + 1, r.top + 1, r.right + 1, r.bottom + 1), br,
                 D2D1_DRAW_TEXT_OPTIONS_CLIP);
    br->SetColor(D2D1::ColorF(1, 1, 1, alpha));
    rt->DrawText(s.c_str(), (UINT32)s.size(), fmt, r, br, D2D1_DRAW_TEXT_OPTIONS_CLIP);
}

// Folder glyph + name, centred together in `r`.
void HeaderLabel(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* br, const std::wstring& text, D2D1_RECT_F r, float alpha) {
    float g = (float)S(15), gap = (float)S(7), maxW = std::max(1.f, r.right - r.left - g - gap - S(8));
    IDWriteTextLayout* lay = nullptr;
    if (FAILED(g_dw->CreateTextLayout(text.c_str(), (UINT32)text.size(), g_tfTitle, maxW, r.bottom - r.top, &lay))) return;
    DWRITE_TEXT_METRICS tm{};
    lay->GetMetrics(&tm);
    float tw = std::min(tm.width, maxW), x = (r.left + r.right - (g + gap + tw)) / 2, cy = (r.top + r.bottom) / 2;
    br->SetColor(D2D1::ColorF(1, 1, 1, alpha));
    float y = cy - g * 0.42f;  // folder: small tab on top of a rounded body
    rt->FillRoundedRectangle({D2D1::RectF(x, y, x + g * 0.45f, y + g * 0.3f), g * 0.1f, g * 0.1f}, br);
    rt->FillRoundedRectangle({D2D1::RectF(x, y + g * 0.16f, x + g, y + g * 0.84f), g * 0.12f, g * 0.12f}, br);
    D2D1_POINT_2F at{x + g + gap - tm.left, r.top};
    br->SetColor(D2D1::ColorF(0, 0, 0, 0.35f * alpha));
    rt->DrawTextLayout({at.x + 1, at.y + 1}, lay, br, D2D1_DRAW_TEXT_OPTIONS_CLIP);
    br->SetColor(D2D1::ColorF(1, 1, 1, alpha));
    rt->DrawTextLayout(at, lay, br, D2D1_DRAW_TEXT_OPTIONS_CLIP);
    lay->Release();
}

void Paint(Fence* f) {
    RECT c;
    GetClientRect(f->hwnd, &c);
    if (!f->rt) {
        auto props = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT,
                                                  D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
                                                  96.f, 96.f);  // 1 unit = 1 pixel; sizes are scaled with S()
        if (FAILED(g_d2d->CreateHwndRenderTarget(props, D2D1::HwndRenderTargetProperties(f->hwnd, D2D1::SizeU(c.right, c.bottom)),
                                                 &f->rt)))
            return;
    }
    ID2D1HwndRenderTarget* rt = f->rt;
    float W = (float)c.right, H = (float)c.bottom, R = (float)Radius(), th = (float)TH();
    rt->BeginDraw();
    rt->Clear(D2D1::ColorF(0, 0, 0, 0));
    ID2D1SolidColorBrush* br = nullptr;
    rt->CreateSolidColorBrush(D2D1::ColorF(0, 0, 0, 0.10f), &br);
    if (br) {
        D2D1_ROUNDED_RECT body{D2D1::RectF(0.5f, 0.5f, W - 0.5f, H - 0.5f), R, R};
        rt->FillRoundedRectangle(body, br);  // flat Fluent card over the acrylic blur
        br->SetColor(D2D1::ColorF(1, 1, 1, 0.10f));
        rt->DrawRoundedRectangle(body, br, 1.f);  // hairline stroke

        for (int k = 0; k < (f->twoTabs ? 2 : 1); ++k) {
            bool active = !f->twoTabs || k == f->activeIdx;
            RECT tr = TabRect(f, k);
            if (f->twoTabs && active) {  // highlighted pill behind the active tab
                br->SetColor(D2D1::ColorF(1, 1, 1, 0.08f));
                rt->FillRoundedRectangle({D2D1::RectF(tr.left + 0.f, tr.top + (float)S(4), tr.right + 0.f, tr.bottom - (float)S(3)),
                                          (float)S(6), (float)S(6)}, br);
            }
            if (active && f->edit) continue;
            HeaderLabel(rt, br, active ? f->title : f->other.title, RF(tr), active ? 0.95f : 0.45f);
        }
        // collapse chevron
        RECT b = CollapseRect(f->hwnd);
        float cx = (b.left + b.right) / 2.f, cy = th / 2.f, a = (float)S(4);
        br->SetColor(D2D1::ColorF(1, 1, 1, 0.6f));
        if (f->collapsed) {
            rt->DrawLine({cx - a / 2, cy - a}, {cx + a / 2, cy}, br, 1.3f);
            rt->DrawLine({cx + a / 2, cy}, {cx - a / 2, cy + a}, br, 1.3f);
        } else {
            rt->DrawLine({cx - a, cy - a / 2}, {cx, cy + a / 2}, br, 1.3f);
            rt->DrawLine({cx, cy + a / 2}, {cx + a, cy - a / 2}, br, 1.3f);
        }

        if (!f->collapsed) {
            br->SetColor(D2D1::ColorF(1, 1, 1, 0.08f));
            rt->DrawLine({R, th}, {W - R, th}, br, 1.f);
            rt->PushAxisAlignedClip(D2D1::RectF(0, th + 1, W, H - 1), D2D1_ANTIALIAS_MODE_ALIASED);
            if (f->items.empty())
                GlassText(rt, br, L"Arraste ícones para cá", g_tfHint, D2D1::RectF(0, th, W, H), 0.5f);
            Grid g = GridOf(f);
            for (int i = 0; i < (int)f->items.size(); ++i) {
                RECT r = CellRect(f, g, i);
                if (r.bottom < TH() || r.top > c.bottom) continue;
                Item& it = f->items[i];
                if (i == f->hover) {
                    br->SetColor(D2D1::ColorF(1, 1, 1, 0.09f));
                    D2D1_RECT_F hr = RF(r);
                    hr = D2D1::RectF(hr.left + S(3), hr.top + S(3), hr.right - S(3), hr.bottom - S(3));
                    rt->FillRoundedRectangle({hr, (float)S(6), (float)S(6)}, br);
                }
                if (!it.bmp) it.bmp = IconBitmap(rt, it.icon);
                if (it.bmp) {
                    float ix = r.left + (CW() - g_iconSz) / 2.f, iy = (float)(r.top + S(6));
                    rt->DrawBitmap(it.bmp, D2D1::RectF(ix, iy, ix + g_iconSz, iy + g_iconSz));
                }
                GlassText(rt, br, it.name, g_tfItem,
                          D2D1::RectF((float)(r.left + S(3)), (float)(r.top + S(10) + g_iconSz), (float)(r.right - S(3)),
                                      (float)(r.bottom - S(2))));
            }
            rt->PopAxisAlignedClip();
        }
    }
    SafeRelease(br);
    if (rt->EndDraw() == D2DERR_RECREATE_TARGET) ReleaseTarget(f);  // GPU reset: rebuilt on next paint
}

void ItemMenu(Fence* f, int i, POINT sp) {
    HMENU m = CreatePopupMenu();
    AppendMenuW(m, MF_STRING, 1, L"Abrir");
    AppendMenuW(m, MF_STRING, 2, L"Mostrar no Explorer");
    AppendMenuW(m, MF_STRING, 3, L"Mover para a Área de Trabalho");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, 4, L"Propriedades");
    SetMenuDefaultItem(m, 1, FALSE);
    SetForegroundWindow(f->hwnd);
    int cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, sp.x, sp.y, 0, f->hwnd, nullptr);
    DestroyMenu(m);
    if (i >= (int)f->items.size()) return;
    std::wstring path = f->items[i].path;
    if (cmd == 1) ShellExecuteW(f->hwnd, nullptr, path.c_str(), nullptr, f->folder.c_str(), SW_SHOWNORMAL);
    if (cmd == 2) ShellExecuteW(f->hwnd, nullptr, L"explorer.exe", (L"/select,\"" + path + L"\"").c_str(), nullptr, SW_SHOWNORMAL);
    if (cmd == 3) MoveFiles(f->hwnd, {path}, KnownFolder(FOLDERID_Desktop));
    if (cmd == 4) SHObjectProperties(f->hwnd, SHOP_FILEPATH, path.c_str(), nullptr);
}

// Returns false if the fence was deleted (caller must not touch it again).
bool FenceMenu(Fence* f, POINT sp) {
    HMENU m = CreatePopupMenu();
    AppendMenuW(m, MF_STRING, 1, L"Nova cerca");
    AppendMenuW(m, MF_STRING, 2, L"Renomear");
    AppendMenuW(m, MF_STRING, 3, f->collapsed ? L"Expandir" : L"Recolher");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, 4, L"Abrir pasta da cerca");
    AppendMenuW(m, MF_STRING, 5, L"Exibir outra pasta...");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    if (f->twoTabs) AppendMenuW(m, MF_STRING, 8, (L"Remover aba \"" + f->title + L"\"").c_str());
    else AppendMenuW(m, MF_STRING, 7, L"Adicionar aba");
    AppendMenuW(m, MF_STRING, 6, L"Remover cerca");
    SetForegroundWindow(f->hwnd);
    int cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, sp.x, sp.y, 0, f->hwnd, nullptr);
    DestroyMenu(m);
    switch (cmd) {
    case 1: NewFence({sp.x + S(40), sp.y + S(40)}, true); break;
    case 2: StartRename(f); break;
    case 3: ToggleCollapse(f); break;
    case 4: ShellExecuteW(f->hwnd, nullptr, f->folder.c_str(), nullptr, nullptr, SW_SHOWNORMAL); break;
    case 5: {
        IFileOpenDialog* dlg = nullptr;  // modern Explorer-style folder picker
        if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg)))) {
            DWORD opts = 0;
            dlg->GetOptions(&opts);
            dlg->SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
            dlg->SetTitle(L"Escolha a pasta exibida nesta aba");
            IShellItem* item = nullptr;
            PWSTR path = nullptr;
            if (SUCCEEDED(dlg->Show(f->hwnd)) && SUCCEEDED(dlg->GetResult(&item)) &&
                SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
                f->folder = path;
                f->title = PathFindFileNameW(path);  // start with the folder's name; rename any time
                SetWindowTextW(f->hwnd, f->title.c_str());
                Watch(f);
                Reload(f);
                Save();
            }
            CoTaskMemFree(path);
            SafeRelease(item);
            dlg->Release();
        }
        break;
    }
    case 7: AddTab(f); break;
    case 8: RemoveTab(f); break;
    case 6: {
        size_t before = g_fences.size();
        DeleteFence(f);
        return g_fences.size() == before;
    }
    }
    return true;
}

LRESULT CALLBACK FenceProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_NCCREATE)
        SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
    Fence* f = FromHwnd(h);
    if (!f) return DefWindowProcW(h, m, w, l);

    switch (m) {
    case WM_NCHITTEST: {
        POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
        ScreenToClient(h, &p);
        RECT c;
        GetClientRect(h, &c);
        int b = S(6);
        bool L = p.x < b, R = p.x >= c.right - b, T = p.y < S(3), B = p.y >= c.bottom - b;
        if (!f->collapsed) {
            if (T && L) return HTTOPLEFT;
            if (T && R) return HTTOPRIGHT;
            if (B && L) return HTBOTTOMLEFT;
            if (B && R) return HTBOTTOMRIGHT;
            if (T) return HTTOP;
            if (B) return HTBOTTOM;
        }
        if (L) return HTLEFT;
        if (R) return HTRIGHT;
        RECT cr = CollapseRect(h);
        if (p.y < TH() && !PtInRect(&cr, p)) return HTCAPTION;  // drag title to move
        return HTCLIENT;
    }
    case WM_WINDOWPOSCHANGING: {  // always sit on the desktop, under normal windows
        auto* wp = reinterpret_cast<WINDOWPOS*>(l);
        wp->hwndInsertAfter = HWND_BOTTOM;
        wp->flags &= ~SWP_NOZORDER;
        return 0;
    }
    case WM_GETMINMAXINFO: {
        auto* mm = reinterpret_cast<MINMAXINFO*>(l);
        mm->ptMinTrackSize = {S(140), f->collapsed ? TH() : TH() + S(60)};
        if (f->collapsed) mm->ptMaxTrackSize.y = TH();
        return 0;
    }
    case WM_SIZE:
        if (f->rt) f->rt->Resize(D2D1::SizeU(LOWORD(l), HIWORD(l)));
        UpdateShape(f);
        ClampScroll(f);
        InvalidateRect(h, nullptr, FALSE);
        return 0;
    case WM_EXITSIZEMOVE:
        Save();
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        BeginPaint(h, &ps);
        Paint(f);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_MOUSEMOVE: {
        POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
        int i = HitItem(f, p);
        if (i != f->hover) {
            f->hover = i;
            InvalidateRect(h, nullptr, FALSE);
            TRACKMOUSEEVENT tme{sizeof tme, TME_LEAVE, h, 0};
            TrackMouseEvent(&tme);
        }
        return 0;
    }
    case WM_MOUSELEAVE:
        f->hover = -1;
        InvalidateRect(h, nullptr, FALSE);
        return 0;
    case WM_LBUTTONDOWN: {
        POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
        int i = HitItem(f, p);
        POINT sp = p;
        ClientToScreen(h, &sp);
        if (i >= 0 && DragDetect(h, sp)) DragItem(f, i);
        return 0;
    }
    case WM_LBUTTONUP: {
        POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
        RECT cr = CollapseRect(h);
        if (PtInRect(&cr, p)) ToggleCollapse(f);
        return 0;
    }
    case WM_LBUTTONDBLCLK: {
        int i = HitItem(f, {GET_X_LPARAM(l), GET_Y_LPARAM(l)});
        if (i >= 0) ShellExecuteW(h, nullptr, f->items[i].path.c_str(), nullptr, f->folder.c_str(), SW_SHOWNORMAL);
        return 0;
    }
    case WM_NCLBUTTONDOWN:
        if (w == HTCAPTION && f->twoTabs) {
            RECT before, after;
            GetWindowRect(h, &before);
            DefWindowProcW(h, m, w, l);  // runs the move loop until the button is released
            GetWindowRect(h, &after);
            POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
            ScreenToClient(h, &p);  // window didn't move, so the client mapping is unchanged
            int k = TabAt(f, p);
            if (EqualRect(&before, &after) && k >= 0 && k != f->activeIdx) {
                SwitchTab(f);
                Save();
            }
            return 0;
        }
        break;
    case WM_NCLBUTTONDBLCLK:
        if (w == HTCAPTION) {  // double-click the title to rename
            StartRename(f);
            return 0;
        }
        break;
    case WM_MOUSEWHEEL:
        f->scroll -= GET_WHEEL_DELTA_WPARAM(w) * CH() / 2 / WHEEL_DELTA;
        ClampScroll(f);
        InvalidateRect(h, nullptr, FALSE);
        return 0;
    case WM_CONTEXTMENU: {
        POINT sp{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
        if (l == -1) GetCursorPos(&sp);
        POINT cp = sp;
        ScreenToClient(h, &cp);
        int i = HitItem(f, cp);
        if (i >= 0) ItemMenu(f, i, sp);
        else FenceMenu(f, sp);  // may delete f: nothing below touches it
        return 0;
    }
    case WM_KEYDOWN:
        if (w == VK_F2) StartRename(f);
        return 0;
    case WM_ENDRENAME:
        EndRename(f, w != 0);
        return 0;
    case WM_DROPFILES: {
        HDROP d = (HDROP)w;
        std::vector<std::wstring> v;
        UINT n = DragQueryFileW(d, 0xFFFFFFFF, nullptr, 0);
        for (UINT i = 0; i < n; ++i) {
            UINT len = DragQueryFileW(d, i, nullptr, 0);
            std::wstring s(len, L'\0');
            DragQueryFileW(d, i, s.data(), len + 1);
            v.push_back(s);
        }
        POINT pt;
        DragQueryPoint(d, &pt);
        DragFinish(d);
        // Position the drop lands on; empty space after the last icon means "at the end".
        Grid g = GridOf(f);
        int to = CellAt(g, pt.x, pt.y, TH() + PAD(), f->scroll, CW(), CH(), (int)f->items.size());
        if (to < 0) to = (int)f->items.size();
        std::vector<size_t> own;  // icons dragged inside this same fence: just reorder
        std::vector<std::wstring> outside;
        for (auto& s : v) {
            size_t i = 0;
            while (i < f->items.size() && !SameFolder(f->items[i].path, s)) ++i;
            if (i < f->items.size()) own.push_back(i);
            else if (!SameFolder(s, f->folder)) outside.push_back(s);
        }
        if (!own.empty()) {
            MoveItems(f->items, own, to);
            f->order.clear();
            for (auto& it : f->items) f->order.push_back(it.file);
            f->hover = -1;
            InvalidateRect(h, nullptr, FALSE);
            Save();
        }
        if (!outside.empty()) {  // new icons land where they were dropped
            std::vector<std::wstring> names;
            for (auto& s : outside) names.push_back(s.substr(s.find_last_of(L"\\/") + 1));
            f->order.insert(f->order.begin() + std::min<size_t>(to, f->order.size()), names.begin(), names.end());
            MoveFiles(h, outside, f->folder);
        }
        return 0;
    }
    case WM_SHELLCHANGE:  // coalesce bursts of change events into one reload
        SetTimer(h, 1, 150, nullptr);
        return 0;
    case WM_TIMER:
        KillTimer(h, 1);
        Reload(f);
        return 0;
    case WM_DESTROY:
        GetWindowRect(h, &f->rc);
        if (f->notify) SHChangeNotifyDeregister(f->notify);
        f->notify = 0;
        ReleaseTarget(f);
        f->hwnd = f->edit = nullptr;
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

// ---------- updates (GitHub Releases; installs only when the user clicks) ----------

std::wstring Widen(const std::string& s) {
    std::wstring w(MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), w.data(), (int)w.size());
    return w;
}

// HTTPS GET into memory; WinHTTP follows GitHub's redirect to its download CDN.
bool HttpGet(const std::wstring& url, std::string& out) {
    wchar_t host[256], path[2048];
    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof uc;
    uc.lpszHostName = host;
    uc.dwHostNameLength = ARRAYSIZE(host);
    uc.lpszUrlPath = path;
    uc.dwUrlPathLength = ARRAYSIZE(path);
    if (!WinHttpCrackUrl(url.c_str(), 0, 0, &uc) || uc.nScheme != INTERNET_SCHEME_HTTPS) return false;
    HINTERNET s = WinHttpOpen(L"FencesX-Updater/" FENCESX_VERSION_W, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0);
    HINTERNET c = s ? WinHttpConnect(s, host, uc.nPort, 0) : nullptr;
    HINTERNET r = c ? WinHttpOpenRequest(c, L"GET", path, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                         WINHTTP_FLAG_SECURE)
                    : nullptr;
    bool ok = r && WinHttpSendRequest(r, WINHTTP_NO_ADDITIONAL_HEADERS, 0, nullptr, 0, 0, 0) &&
              WinHttpReceiveResponse(r, nullptr);
    DWORD status = 0, sz = sizeof status;
    if (ok)
        WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
                            &status, &sz, WINHTTP_NO_HEADER_INDEX);
    ok = ok && status == 200;
    out.clear();
    for (DWORD n = 0; ok && WinHttpQueryDataAvailable(r, &n) && n;) {
        size_t o = out.size();
        out.resize(o + n);
        DWORD got = 0;
        ok = WinHttpReadData(r, &out[o], n, &got) != 0;
        out.resize(o + got);
    }
    if (r) WinHttpCloseHandle(r);
    if (c) WinHttpCloseHandle(c);
    if (s) WinHttpCloseHandle(s);
    return ok;
}

struct UpdateResult {
    std::string tag, url;  // check result
    std::wstring file;     // downloaded installer
};

DWORD WINAPI CheckThread(LPVOID) {
    auto* u = new UpdateResult;
    std::string json;
    if (HttpGet(kReleaseApi, json)) {
        u->tag = JsonString(json, "tag_name");
        u->url = AssetUrl(json, kSetupName);
    }
    PostMessageW(g_tray, WM_UPDATE, 0, (LPARAM)u);
    return 0;
}

DWORD WINAPI DownloadThread(LPVOID arg) {
    auto* u = static_cast<UpdateResult*>(arg);  // owns a copy of tag/url: no shared state with the UI thread
    std::string data;
    if (HttpGet(Widen(u->url), data) && data.size() > 2 && data[0] == 'M' && data[1] == 'Z') {  // a real .exe
        wchar_t tmp[MAX_PATH];
        GetTempPathW(MAX_PATH, tmp);
        std::wstring file = std::wstring(tmp) + L"FencesX-Setup-" + Widen(u->tag) + L".exe";
        HANDLE h = CreateFileW(file.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
        DWORD n = 0;
        if (h != INVALID_HANDLE_VALUE) {
            if (WriteFile(h, data.data(), (DWORD)data.size(), &n, nullptr) && n == data.size()) u->file = file;
            CloseHandle(h);
        }
    }
    PostMessageW(g_tray, WM_UPDATE, 1, (LPARAM)u);
    return 0;
}

void CheckForUpdates(bool manual) {
    g_manualCheck = manual;
    if (HANDLE t = CreateThread(nullptr, 0, CheckThread, nullptr, 0, nullptr)) CloseHandle(t);
}

void ShowBalloon(const std::wstring& title, const std::wstring& text) {
    NOTIFYICONDATAW n{};
    n.cbSize = sizeof n;
    n.hWnd = g_tray;
    n.uID = 1;
    n.uFlags = NIF_INFO;
    n.dwInfoFlags = NIIF_INFO;
    lstrcpynW(n.szInfoTitle, title.c_str(), ARRAYSIZE(n.szInfoTitle));
    lstrcpynW(n.szInfo, text.c_str(), ARRAYSIZE(n.szInfo));
    Shell_NotifyIconW(NIM_MODIFY, &n);
}

// Only ever runs after the user clicked "install".
void InstallUpdate() {
    if (g_updUrl.empty() || g_downloading) return;
    std::wstring q = L"Instalar o FencesX " + Widen(g_updTag) + L" agora?\n\nO FencesX será fechado e reaberto após a atualização.";
    if (MessageBoxW(g_tray, q.c_str(), kAppName, MB_YESNO | MB_ICONQUESTION | MB_SETFOREGROUND) != IDYES) return;
    auto* job = new UpdateResult{g_updTag, g_updUrl, L""};
    g_downloading = true;
    if (HANDLE t = CreateThread(nullptr, 0, DownloadThread, job, 0, nullptr)) CloseHandle(t);
    else g_downloading = false, delete job;
}

void OnUpdateMessage(WPARAM w, UpdateResult* u) {
    if (w == 0) {  // check finished
        bool valid = !u->url.empty() && u->url.rfind(kDownloadPrefix, 0) == 0;  // only our own GitHub releases
        if (valid && IsNewerVersion(u->tag, FENCESX_VERSION)) {
            bool isNew = u->tag != g_updTag;
            g_updTag = u->tag;
            g_updUrl = u->url;
            if (isNew || g_manualCheck)
                ShowBalloon(L"Nova versão do FencesX: " + Widen(u->tag), L"Clique aqui para instalar.");
        } else if (g_manualCheck) {
            MessageBoxW(g_tray, u->tag.empty() ? L"Não foi possível verificar atualizações agora." : L"Você já tem a versão mais recente.",
                        kAppName, MB_OK | MB_ICONINFORMATION | MB_SETFOREGROUND);
        }
        g_manualCheck = false;
    } else {  // download finished
        g_downloading = false;
        if (u->file.empty() ||
            (INT_PTR)ShellExecuteW(nullptr, L"open", u->file.c_str(), L"/SILENT /SUPPRESSMSGBOXES /NORESTART", nullptr,
                                   SW_SHOWNORMAL) <= 32)
            MessageBoxW(g_tray, L"Não foi possível baixar ou iniciar a atualização. Tente novamente mais tarde.", kAppName,
                        MB_OK | MB_ICONWARNING | MB_SETFOREGROUND);
        else
            DestroyWindow(g_tray);  // exit so the installer can replace the exe; it reopens FencesX when done
    }
    delete u;
}

// ---------- tray ----------

void AddTrayIcon() {
    NOTIFYICONDATAW n{};
    n.cbSize = sizeof n;
    n.hWnd = g_tray;
    n.uID = 1;
    n.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    n.uCallbackMessage = WM_TRAY;
    n.hIcon = g_iconSm;
    lstrcpynW(n.szTip, L"FencesX " FENCESX_VERSION_W, ARRAYSIZE(n.szTip));
    Shell_NotifyIconW(NIM_ADD, &n);
}

bool IsAutostart() {
    return RegGetValueW(HKEY_CURRENT_USER, kRunKey, kAppName, RRF_RT_REG_SZ, nullptr, nullptr, nullptr) == ERROR_SUCCESS;
}

void SetAutostart(bool on) {
    HKEY k;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_SET_VALUE, &k) != ERROR_SUCCESS) return;
    if (on) {
        wchar_t exe[MAX_PATH];
        GetModuleFileNameW(nullptr, exe, MAX_PATH);
        std::wstring v = L"\"" + std::wstring(exe) + L"\"";
        RegSetValueExW(k, kAppName, 0, REG_SZ, (const BYTE*)v.c_str(), DWORD((v.size() + 1) * sizeof(wchar_t)));
    } else {
        RegDeleteValueW(k, kAppName);
    }
    RegCloseKey(k);
}

void SetVisible(bool v) {
    g_visible = v;
    for (auto* f : g_fences)
        if (f->hwnd) ShowWindow(f->hwnd, v ? SW_SHOWNOACTIVATE : SW_HIDE);
}

POINT WorkAreaCenter() {
    RECT wa;
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    return {(wa.left + wa.right) / 2, (wa.top + wa.bottom) / 3};
}

void TrayMenu() {
    HMENU m = CreatePopupMenu();
    if (!g_updTag.empty()) {
        AppendMenuW(m, MF_STRING | (g_downloading ? MF_GRAYED : 0), 5, (L"Instalar atualização " + Widen(g_updTag)).c_str());
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    }
    AppendMenuW(m, MF_STRING, 1, L"Nova cerca");
    AppendMenuW(m, MF_STRING, 2, g_visible ? L"Ocultar cercas" : L"Mostrar cercas");
    AppendMenuW(m, MF_STRING | (IsAutostart() ? MF_CHECKED : 0), 3, L"Iniciar com o Windows");
    AppendMenuW(m, MF_STRING, 6, L"Verificar atualizações");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, 4, L"Sair");
    POINT p;
    GetCursorPos(&p);
    SetForegroundWindow(g_tray);
    int cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, p.x, p.y, 0, g_tray, nullptr);
    DestroyMenu(m);
    if (cmd == 1) { SetVisible(true); NewFence(WorkAreaCenter(), true); }
    if (cmd == 2) SetVisible(!g_visible);
    if (cmd == 3) SetAutostart(!IsAutostart());
    if (cmd == 5) InstallUpdate();
    if (cmd == 6) CheckForUpdates(true);
    if (cmd == 4) DestroyWindow(g_tray);
}

LRESULT CALLBACK TrayProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == g_taskbarCreated && m) {  // Explorer restarted: restore tray icon and any fence it took down
        AddTrayIcon();
        HWND progman = FindWindowW(L"Progman", nullptr);
        for (auto* f : g_fences) {
            if (f->hwnd && IsWindow(f->hwnd)) SetWindowLongPtrW(f->hwnd, GWLP_HWNDPARENT, (LONG_PTR)progman);
            else CreateFenceWindow(f);
        }
        return 0;
    }
    switch (m) {
    case WM_TRAY:
        if (LOWORD(l) == WM_RBUTTONUP) TrayMenu();
        if (LOWORD(l) == WM_LBUTTONDBLCLK) SetVisible(!g_visible);
        if (LOWORD(l) == NIN_BALLOONUSERCLICK) InstallUpdate();
        return 0;
    case WM_UPDATE:
        OnUpdateMessage(w, reinterpret_cast<UpdateResult*>(l));
        return 0;
    case WM_TIMER:  // first check shortly after start, then once a day
        SetTimer(h, 1, kCheckEveryMs, nullptr);
        CheckForUpdates(false);
        return 0;
    case WM_QUERYENDSESSION:
        Save();
        return TRUE;
    case WM_DESTROY: {
        Save();
        NOTIFYICONDATAW n{};
        n.cbSize = sizeof n;
        n.hWnd = h;
        n.uID = 1;
        Shell_NotifyIconW(NIM_DELETE, &n);
        PostQuitMessage(0);
        return 0;
    }
    }
    return DefWindowProcW(h, m, w, l);
}

void Load() {
    const wchar_t* ini = g_ini.c_str();
    int n = GetPrivateProfileIntW(L"General", L"Count", 0, ini);
    for (int i = 0; i < n; ++i) {
        std::wstring s = L"Fence" + std::to_wstring(i);
        wchar_t buf[1024];
        auto* f = new Fence;
        GetPrivateProfileStringW(s.c_str(), L"Title", L"Cerca", buf, 1024, ini);
        f->title = buf;
        GetPrivateProfileStringW(s.c_str(), L"Folder", L"", buf, 1024, ini);
        f->folder = *buf ? buf : UniqueFolder(f->title);
        SHCreateDirectoryExW(nullptr, f->folder.c_str(), nullptr);  // recreate if it was removed
        int x = GetPrivateProfileIntW(s.c_str(), L"X", 100, ini), y = GetPrivateProfileIntW(s.c_str(), L"Y", 100, ini);
        int wdt = std::max(S(140), (int)GetPrivateProfileIntW(s.c_str(), L"W", S(360), ini));
        f->expandedH = std::max(TH() + S(60), (int)GetPrivateProfileIntW(s.c_str(), L"H", S(240), ini));
        f->collapsed = GetPrivateProfileIntW(s.c_str(), L"Collapsed", 0, ini) != 0;
        std::vector<wchar_t> ord(32768);
        GetPrivateProfileStringW(s.c_str(), L"Order", L"", ord.data(), (DWORD)ord.size(), ini);
        f->order = SplitOrder(ord.data());
        GetPrivateProfileStringW(s.c_str(), L"Folder2", L"", buf, 1024, ini);
        if (*buf) {
            f->twoTabs = true;
            f->other.folder = buf;
            SHCreateDirectoryExW(nullptr, buf, nullptr);
            GetPrivateProfileStringW(s.c_str(), L"Title2", L"Aba", buf, 1024, ini);
            f->other.title = buf;
            GetPrivateProfileStringW(s.c_str(), L"Order2", L"", ord.data(), (DWORD)ord.size(), ini);
            f->other.order = SplitOrder(ord.data());
            if (GetPrivateProfileIntW(s.c_str(), L"ActiveTab", 0, ini) == 1) {  // make the right tab the live one
                std::swap(f->title, f->other.title);
                std::swap(f->folder, f->other.folder);
                std::swap(f->order, f->other.order);
                f->activeIdx = 1;
            }
        }
        f->rc = {x, y, x + wdt, y + (f->collapsed ? TH() : f->expandedH)};
        if (!MonitorFromRect(&f->rc, MONITOR_DEFAULTTONULL))  // monitor gone: bring it back on screen
            OffsetRect(&f->rc, 100 - f->rc.left, 100 - f->rc.top);
        g_fences.push_back(f);
        CreateFenceWindow(f);
    }
}

}  // namespace

int WINAPI wWinMain(HINSTANCE hi, HINSTANCE, PWSTR, int) {
    CreateMutexW(nullptr, TRUE, L"Local\\FencesX.SingleInstance");
    if (GetLastError() == ERROR_ALREADY_EXISTS) return 0;
    OleInitialize(nullptr);
    INITCOMMONCONTROLSEX icc{sizeof icc, ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&icc);
    g_inst = hi;

    HDC dc = GetDC(nullptr);
    g_dpi = GetDeviceCaps(dc, LOGPIXELSX);
    ReleaseDC(nullptr, dc);
    NONCLIENTMETRICSW ncm{};
    ncm.cbSize = sizeof ncm;
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof ncm, &ncm, 0);
    ncm.lfMessageFont.lfWeight = FW_SEMIBOLD;
    g_bold = CreateFontIndirectW(&ncm.lfMessageFont);
    D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &g_d2d);
    DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(&g_dw));
    CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&g_wic));
    if (!g_d2d || !g_dw || !g_wic) {
        MessageBoxW(nullptr, L"Não foi possível iniciar a renderização gráfica (Direct2D).", kAppName, MB_ICONERROR);
        return 1;
    }
    auto family = [&](const wchar_t* want) -> const wchar_t* {  // Segoe UI Variable on Windows 11, else the UI font
        IDWriteFontCollection* fc = nullptr;
        UINT32 idx;
        BOOL found = FALSE;
        if (SUCCEEDED(g_dw->GetSystemFontCollection(&fc, FALSE))) fc->FindFamilyName(want, &idx, &found);
        SafeRelease(fc);
        return found ? want : ncm.lfMessageFont.lfFaceName;
    };
    auto format = [&](IDWriteTextFormat** out, const wchar_t* face, float px, DWRITE_FONT_WEIGHT weight, bool wrap) {
        g_dw->CreateTextFormat(family(face), nullptr, weight, DWRITE_FONT_STYLE_NORMAL,
                               DWRITE_FONT_STRETCH_NORMAL, px, L"", out);
        IDWriteTextFormat* t = *out;
        t->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        t->SetParagraphAlignment(wrap ? DWRITE_PARAGRAPH_ALIGNMENT_NEAR : DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        t->SetWordWrapping(wrap ? DWRITE_WORD_WRAPPING_EMERGENCY_BREAK : DWRITE_WORD_WRAPPING_NO_WRAP);
        DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
        IDWriteInlineObject* dots = nullptr;
        g_dw->CreateEllipsisTrimmingSign(t, &dots);
        t->SetTrimming(&trim, dots);
        SafeRelease(dots);
    };
    format(&g_tfTitle, L"Segoe UI Variable Display", (float)S(15), DWRITE_FONT_WEIGHT_SEMI_BOLD, false);
    g_tfTitle->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
    format(&g_tfItem, L"Segoe UI Variable Text", (float)S(12), DWRITE_FONT_WEIGHT_NORMAL, true);
    format(&g_tfHint, L"Segoe UI Variable Text", (float)S(12), DWRITE_FONT_WEIGHT_NORMAL, false);

    SHFILEINFOW sfi{};
    g_iml = (HIMAGELIST)SHGetFileInfoW(L"C:\\", 0, &sfi, sizeof sfi, SHGFI_SYSICONINDEX | SHGFI_LARGEICON);
    int ih = 0;
    ImageList_GetIconSize(g_iml, &g_iconSz, &ih);
    g_icon = (HICON)LoadImageW(hi, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), 0);
    g_iconSm = (HICON)LoadImageW(hi, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0);

    g_root = KnownFolder(FOLDERID_Profile) + L"\\FencesX";
    SHCreateDirectoryExW(nullptr, g_root.c_str(), nullptr);
    std::wstring cfg = KnownFolder(FOLDERID_RoamingAppData) + L"\\FencesX";
    SHCreateDirectoryExW(nullptr, cfg.c_str(), nullptr);
    g_ini = cfg + L"\\fencesx.ini";

    WNDCLASSEXW wc{sizeof wc};
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = FenceProc;
    wc.hInstance = hi;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = g_icon;
    wc.lpszClassName = kFenceClass;
    RegisterClassExW(&wc);
    wc.style = 0;
    wc.lpfnWndProc = TrayProc;
    wc.lpszClassName = kTrayClass;
    RegisterClassExW(&wc);

    g_taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    // A hidden top-level window (not message-only) so it receives the TaskbarCreated broadcast.
    g_tray = CreateWindowExW(0, kTrayClass, kAppName, WS_OVERLAPPED, 0, 0, 0, 0, nullptr, nullptr, hi, nullptr);
    AddTrayIcon();
    Load();
    if (g_fences.empty()) NewFence(WorkAreaCenter(), false);
    SetTimer(g_tray, 1, kCheckDelayMs, nullptr);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    OleUninitialize();
    return 0;
}
