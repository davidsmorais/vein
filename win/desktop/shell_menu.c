// The menu that Windows itself has for files, with the entries that Git, archivers, editors and other
// programs add to it.
//
// Each menu has its own thread, because the programs behind the entries can be slow or can hang. They
// must also have a thread that continues to answer messages when their entry does its work. Only the
// newest menu counts. The code tells an older menu to end, and does not wait for a menu that hangs.
#include "../core/vein_win.h"
#include <ole2.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <stdlib.h>
#include <string.h>

#define FIRST_ID 1
#define LAST_ID 0x7fff
#define MAX_DEPTH 3
#define ICON_MAX 64

#define SAY_RUN (WM_APP + 1) // wParam is the id of the entry
#define SAY_END (WM_APP + 2)

typedef struct Ask {
    LONG turn;
    uint8_t *list; // paths with a NUL between them
    size_t len;
    bool inside;  // the menu of the folder's background, not of the folder
    bool classic; // let Windows show the menu, and do not give its entries
} Ask;

// The data for the window procedure, one per thread.
typedef struct Shown {
    IContextMenu *menu;
    IContextMenu2 *menu2;
    IContextMenu3 *menu3;
    HMENU handle;
    HWND owner;
} Shown;

static SRWLOCK g_lock = SRWLOCK_INIT;
static volatile LONG g_turn;
static HWND g_owner;   // of the newest menu, after it exists
static Blob *g_answer; // its entries, until the window takes them

// ---------------------------------------------------------------- how to read a menu

// Programs frequently make submenus and pictures only when a window asks for them. This function asks.
static LRESULT forward(Shown *s, UINT msg, WPARAM w, LPARAM l) {
    LRESULT r = 0;
    if (s->menu3) IContextMenu3_HandleMenuMsg2(s->menu3, msg, w, l, &r);
    else if (s->menu2) IContextMenu2_HandleMenuMsg(s->menu2, msg, w, l);
    return r;
}

static HBITMAP canvas(int w, int h, uint32_t **bits) {
    BITMAPINFO info = {.bmiHeader = {.biSize = sizeof(BITMAPINFOHEADER), .biWidth = w, .biHeight = -h, .biPlanes = 1, .biBitCount = 32}};
    return CreateDIBSection(NULL, &info, DIB_RGB_COLORS, (void **)bits, NULL, 0);
}

// The picture of an entry that draws its picture itself.
static HBITMAP drawn_picture(Shown *s, const MENUITEMINFOW *item) {
    int side = GetSystemMetrics(SM_CXSMICON);
    uint32_t *bits = NULL;
    MEASUREITEMSTRUCT size = {.CtlType = ODT_MENU, .itemID = item->wID, .itemData = item->dwItemData};
    forward(s, WM_MEASUREITEM, 0, (LPARAM)&size);
    HDC dc = CreateCompatibleDC(NULL);
    HBITMAP bmp = dc ? canvas(side, side, &bits) : NULL;
    if (bmp) {
        HGDIOBJ old = SelectObject(dc, bmp);
        DRAWITEMSTRUCT draw = {.CtlType = ODT_MENU, .itemID = item->wID, .itemAction = ODA_DRAWENTIRE, .hwndItem = (HWND)s->handle, .hDC = dc, .rcItem = {0, 0, side, side}, .itemData = item->dwItemData};
        forward(s, WM_DRAWITEM, 0, (LPARAM)&draw);
        GdiFlush();
        SelectObject(dc, old);
    }
    if (dc) DeleteDC(dc);
    return bmp;
}

// u32 width, u32 height and that many RGBA pixels. Two zeros when there is no picture.
static void put_picture(Blob *b, Shown *s, const MENUITEMINFOW *item) {
    HBITMAP bmp = item->hbmpItem ? item->hbmpItem : item->hbmpUnchecked, own = NULL;
    if (bmp == HBMMENU_CALLBACK) bmp = own = drawn_picture(s, item);
    BITMAP is = {0};
    uint32_t size[2] = {0, 0}, *bits = NULL;
    // The small numbers are for pictures of Windows, such as the close button.
    if ((uintptr_t)bmp > 16 && GetObjectW(bmp, sizeof is, &is) && is.bmWidth > 0 && is.bmHeight > 0 && is.bmWidth <= ICON_MAX && is.bmHeight <= ICON_MAX) bits = calloc((size_t)is.bmWidth * is.bmHeight, 4);
    if (bits) {
        BITMAPINFO info = {.bmiHeader = {.biSize = sizeof(BITMAPINFOHEADER), .biWidth = is.bmWidth, .biHeight = -is.bmHeight, .biPlanes = 1, .biBitCount = 32}};
        HDC dc = GetDC(NULL);
        if (GetDIBits(dc, bmp, 0, (UINT)is.bmHeight, bits, &info, DIB_RGB_COLORS)) size[0] = (uint32_t)is.bmWidth, size[1] = (uint32_t)is.bmHeight;
        ReleaseDC(NULL, dc);
    }
    size_t n = (size_t)size[0] * size[1];
    bool see = false; // true if it has an alpha channel
    for (size_t i = 0; i < n; i++) see |= bits[i] >> 24 != 0;
    for (size_t i = 0; i < n; i++) {
        uint32_t a = see ? bits[i] >> 24 : own ? (bits[i] ? 255 : 0) : 255, out = a << 24;
        // From BGRA with premultiplied alpha to plain RGBA.
        for (int c = 0; c < 3 && a; c++) {
            uint32_t v = (bits[i] >> (16 - 8 * c) & 255) * 255 / a;
            out |= (v > 255 ? 255 : v) << (8 * c);
        }
        bits[i] = out;
    }
    blob_put(b, size, sizeof size);
    if (n) blob_put(b, bits, n * 4);
    free(bits);
    if (own) DeleteObject(own);
}

// The label without the marks for its shortcut letter and without its keys.
static void plain_label(wchar_t *w) {
    wchar_t *to = w;
    for (const wchar_t *from = w; *from && *from != L'\t'; from++) {
        if (*from == L'&' && *++from == 0) break;
        *to++ = *from;
    }
    *to = 0;
}

enum { IS_LINE = 1, IS_OPEN = 2, IS_CLOSE = 4, IS_OFF = 8, IS_TICKED = 16 };

// One record: u8 flags, u32 id, the picture, label NUL, verb NUL. The entries of a submenu come after
// the record (`IS_OPEN`), up to a record that contains only `IS_CLOSE`.
static void put_record(Blob *b, Shown *s, uint8_t flags, const MENUITEMINFOW *item, const wchar_t *label, const wchar_t *verb) {
    static const MENUITEMINFOW nothing;
    uint32_t id = item ? item->wID : 0;
    blob_put(b, &flags, 1);
    blob_put(b, &id, 4);
    put_picture(b, s, item ? item : &nothing);
    blob_put_wide(b, label);
    blob_put_wide(b, verb);
}

static void put_entries(Blob *b, Shown *s, HMENU menu, int depth) {
    int n = GetMenuItemCount(menu);
    for (int i = 0; i < n; i++) {
        wchar_t label[260] = L"", verb[128] = L"";
        MENUITEMINFOW item = {.cbSize = sizeof item, .fMask = MIIM_FTYPE | MIIM_ID | MIIM_STATE | MIIM_SUBMENU | MIIM_STRING | MIIM_BITMAP | MIIM_CHECKMARKS | MIIM_DATA, .dwTypeData = label, .cch = 259};
        if (!GetMenuItemInfoW(menu, (UINT)i, TRUE, &item)) continue;
        if (item.fType & MFT_SEPARATOR) { put_record(b, s, IS_LINE, NULL, L"", L""); continue; }
        plain_label(label);
        if (!label[0]) continue;
        uint8_t flags = (item.fState & MFS_DISABLED ? IS_OFF : 0) | (item.fState & MFS_CHECKED ? IS_TICKED : 0);
        if (item.wID >= FIRST_ID && item.wID <= LAST_ID && FAILED(IContextMenu_GetCommandString(s->menu, item.wID - FIRST_ID, GCS_VERBW, NULL, (LPSTR)verb, 127))) verb[0] = 0;
        if (!item.hSubMenu) { put_record(b, s, flags, &item, label, verb); continue; }
        if (depth == MAX_DEPTH) continue;
        forward(s, WM_INITMENUPOPUP, (WPARAM)item.hSubMenu, MAKELPARAM(i, FALSE));
        put_record(b, s, flags | IS_OPEN, &item, label, verb);
        put_entries(b, s, item.hSubMenu, depth + 1);
        put_record(b, s, IS_CLOSE, NULL, L"", L"");
    }
}

// ---------------------------------------------------------------- the thread of a menu

static LRESULT CALLBACK owner_proc(HWND h, UINT msg, WPARAM w, LPARAM l) {
    Shown *s = (Shown *)GetWindowLongPtrW(h, GWLP_USERDATA);
    if (s && (msg == WM_INITMENUPOPUP || msg == WM_DRAWITEM || msg == WM_MEASUREITEM || msg == WM_MENUCHAR)) {
        LRESULT r = forward(s, msg, w, l);
        return msg == WM_MENUCHAR ? r : msg != WM_INITMENUPOPUP;
    }
    return DefWindowProcW(h, msg, w, l);
}

static HWND make_owner(Shown *s) {
    static const wchar_t name[] = L"VeinShellMenu";
    WNDCLASSW kind = {.lpfnWndProc = owner_proc, .hInstance = GetModuleHandleW(NULL), .lpszClassName = name};
    RegisterClassW(&kind); // fails when the class already exists
    HWND h = CreateWindowExW(WS_EX_TOOLWINDOW, name, L"", WS_POPUP, 0, 0, 0, 0, NULL, NULL, kind.hInstance, NULL);
    if (h) SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)s);
    return h;
}

static IContextMenu *menu_inside(const Ask *ask, HWND owner) {
    wchar_t *dir = widen(ask->list, strnlen((const char *)ask->list, ask->len));
    PIDLIST_ABSOLUTE id = NULL;
    IShellFolder *folder = NULL;
    IContextMenu *menu = NULL;
    if (dir && SUCCEEDED(SHParseDisplayName(dir, NULL, &id, 0, NULL)) && SUCCEEDED(SHBindToObject(NULL, id, NULL, &IID_IShellFolder, (void **)&folder)))
        IShellFolder_CreateViewObject(folder, owner, &IID_IContextMenu, (void **)&menu);
    if (folder) IShellFolder_Release(folder);
    ILFree(id);
    free(dir);
    return menu;
}

static IContextMenu *menu_of(const Ask *ask) {
    UINT many = 0, got = 0;
    for (size_t i = 0; i < ask->len; i++) many += ask->list[i] == 0;
    PIDLIST_ABSOLUTE *ids = calloc(many ? many : 1, sizeof *ids);
    for (size_t i = 0; ids && i < ask->len && got < many;) {
        size_t n = strnlen((const char *)ask->list + i, ask->len - i);
        wchar_t *w = widen(ask->list + i, n);
        if (w && SUCCEEDED(SHParseDisplayName(w, NULL, &ids[got], 0, NULL))) got++;
        free(w);
        i += n + 1;
    }
    IShellItemArray *items = NULL;
    IContextMenu *menu = NULL;
    if (got && SUCCEEDED(SHCreateShellItemArrayFromIDLists(got, (PCIDLIST_ABSOLUTE_ARRAY)ids, &items))) {
        IShellItemArray_BindToHandler(items, NULL, &BHID_SFUIObject, &IID_IContextMenu, (void **)&menu);
        IShellItemArray_Release(items);
    }
    for (UINT i = 0; i < got; i++) ILFree(ids[i]);
    free(ids);
    return menu;
}

static void run_entry(Shown *s, UINT id) {
    CMINVOKECOMMANDINFOEX go = {.cbSize = sizeof go, .fMask = CMIC_MASK_UNICODE | CMIC_MASK_PTINVOKE | CMIC_MASK_ASYNCOK, .hwnd = g_hwnd, .nShow = SW_SHOWNORMAL};
    go.lpVerb = MAKEINTRESOURCEA(id - FIRST_ID);
    go.lpVerbW = MAKEINTRESOURCEW(id - FIRST_ID);
    GetCursorPos(&go.ptInvoke);
    if (GetKeyState(VK_SHIFT) < 0) go.fMask |= CMIC_MASK_SHIFT_DOWN;
    if (GetKeyState(VK_CONTROL) < 0) go.fMask |= CMIC_MASK_CONTROL_DOWN;
    IContextMenu_InvokeCommand(s->menu, (CMINVOKECOMMANDINFO *)&go);
}

// The menu as Windows draws it. Returns the entry that the user selected, or 0.
static UINT show_classic(Shown *s) {
    // When the user releases the button that opened the menu, that must not select an entry.
    for (int i = 0; i < 100 && GetAsyncKeyState(VK_RBUTTON) < 0; i++) Sleep(10);
    POINT at;
    GetCursorPos(&at);
    SetForegroundWindow(s->owner); // if not, a click in a different place would not close it
    UINT id = (UINT)TrackPopupMenuEx(s->handle, TPM_RETURNCMD | TPM_RIGHTBUTTON, at.x, at.y, s->owner, NULL);
    SetForegroundWindow(g_hwnd);
    return id;
}

// Publishes the entries, and waits until the user selects one. Returns that entry, or 0.
static UINT hand_over(Shown *s, LONG turn) {
    Blob *b = blob_new();
    if (b) put_entries(b, s, s->handle, 1);
    AcquireSRWLockExclusive(&g_lock);
    bool wanted = b && turn == g_turn;
    if (wanted) {
        blob_drop(g_answer);
        g_answer = b;
        g_owner = s->owner;
    } else blob_drop(b);
    ReleaseSRWLockExclusive(&g_lock);
    if (!wanted) return 0;
    watch_hit(WATCH_SHELL);
    MSG m;
    UINT id = 0;
    while (GetMessageW(&m, NULL, 0, 0) > 0) {
        if (m.hwnd == s->owner && m.message == SAY_END) break;
        if (m.hwnd == s->owner && m.message == SAY_RUN) { id = (UINT)m.wParam; break; }
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    AcquireSRWLockExclusive(&g_lock);
    if (g_owner == s->owner) g_owner = NULL;
    ReleaseSRWLockExclusive(&g_lock);
    return id;
}

static void serve(const Ask *ask) {
    Shown s = {0};
    s.owner = make_owner(&s);
    s.menu = ask->inside ? menu_inside(ask, s.owner) : menu_of(ask);
    s.handle = CreatePopupMenu();
    UINT how = CMF_NORMAL | (ask->classic ? CMF_EXTENDEDVERBS : 0);
    if (s.menu && s.handle && SUCCEEDED(IContextMenu_QueryContextMenu(s.menu, s.handle, 0, FIRST_ID, LAST_ID, how))) {
        IContextMenu_QueryInterface(s.menu, &IID_IContextMenu3, (void **)&s.menu3);
        IContextMenu_QueryInterface(s.menu, &IID_IContextMenu2, (void **)&s.menu2);
        UINT id = !ask->classic ? hand_over(&s, ask->turn) : ask->turn == g_turn ? show_classic(&s) : 0;
        if (id) run_entry(&s, id);
    }
    if (s.menu3) IContextMenu3_Release(s.menu3);
    if (s.menu2) IContextMenu2_Release(s.menu2);
    if (s.menu) IContextMenu_Release(s.menu);
    if (s.handle) DestroyMenu(s.handle);
    if (s.owner) DestroyWindow(s.owner);
}

static DWORD WINAPI menu_main(LPVOID arg) {
    Ask *ask = arg;
    LONG busy = 0;
    IUnknown *here = NULL;
    HRESULT init = OleInitialize(NULL);
    // Entries that continue to work in the background keep a reference to this, and thus to the thread.
    if (SUCCEEDED(SHCreateThreadRef(&busy, &here))) SHSetThreadRef(here);
    serve(ask);
    SHSetThreadRef(NULL);
    if (here) IUnknown_Release(here);
    MSG m;
    while (busy > 0 && GetMessageW(&m, NULL, 0, 0) > 0) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    if (SUCCEEDED(init)) OleUninitialize();
    free(ask->list);
    free(ask);
    return 0;
}

// ---------------------------------------------------------------- the requests of the window

static void end_menu(void) {
    InterlockedIncrement(&g_turn);
    if (g_owner) PostMessageW(g_owner, SAY_END, 0, 0);
    g_owner = NULL;
    blob_drop(g_answer);
    g_answer = NULL;
}

// Asks for the menu of the files in `list`. With `how` & 1, asks for the menu of the background of the
// folder in `list`. `WATCH_SHELL` tells when `vein_shell_take` has the entries. With `how` & 2, Windows
// shows the menu.
void vein_shell_ask(const uint8_t *list, size_t n, uint32_t how) {
    Ask *ask = calloc(1, sizeof *ask);
    uint8_t *copy = malloc(n ? n : 1);
    if (!ask || !copy) { free(ask); free(copy); return; }
    memcpy(copy, list, n);
    AcquireSRWLockExclusive(&g_lock);
    end_menu();
    *ask = (Ask){.turn = g_turn, .list = copy, .len = n, .inside = how & 1, .classic = how & 2};
    ReleaseSRWLockExclusive(&g_lock);
    HANDLE t = CreateThread(NULL, 0, menu_main, ask, 0, NULL);
    if (t) CloseHandle(t);
    else { free(copy); free(ask); }
}

uint64_t vein_shell_take(void) {
    AcquireSRWLockExclusive(&g_lock);
    Blob *b = g_answer;
    g_answer = NULL;
    ReleaseSRWLockExclusive(&g_lock);
    return (uint64_t)(uintptr_t)b;
}

// Runs an entry of the newest menu, and that ends the menu.
void vein_shell_run(uint32_t id) {
    AcquireSRWLockExclusive(&g_lock);
    if (g_owner) PostMessageW(g_owner, SAY_RUN, id, 0);
    g_owner = NULL;
    ReleaseSRWLockExclusive(&g_lock);
}

// The menu closed and the user selected no entry.
void vein_shell_end(void) {
    AcquireSRWLockExclusive(&g_lock);
    end_menu();
    ReleaseSRWLockExclusive(&g_lock);
}
