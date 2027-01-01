// The menu that a right click on the taskbar button opens.
#include "../core/vein_win.h"
#include <ole2.h>
#include <shellapi.h>
#include <shlobj.h>
#include <propsys.h>
#include <shlwapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const PROPERTYKEY k_title = {{0xF29F85E0, 0x4FF9, 0x1068, {0xAB, 0x91, 0x08, 0x00, 0x2B, 0x27, 0xB3, 0xD9}}, 2};

// A menu entry that starts this program. `args` already has its quotes.
static IShellLinkW *jump_link(wchar_t *title, const wchar_t *args, const wchar_t *tip) {
    wchar_t exe[MAX_PATH];
    DWORD len = GetModuleFileNameW(NULL, exe, MAX_PATH);
    if (!len || len == MAX_PATH) return NULL;
    IShellLinkW *l = NULL;
    if (FAILED(CoCreateInstance(&CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, &IID_IShellLinkW, (void **)&l))) return NULL;
    IPropertyStore *ps = NULL;
    PROPVARIANT v = {.vt = VT_LPWSTR, .pwszVal = title};
    bool ok = SUCCEEDED(IShellLinkW_SetPath(l, exe)) && SUCCEEDED(IShellLinkW_SetArguments(l, args)) &&
              SUCCEEDED(IShellLinkW_SetIconLocation(l, exe, 0)) &&
              SUCCEEDED(IShellLinkW_QueryInterface(l, &IID_IPropertyStore, (void **)&ps)) &&
              SUCCEEDED(IPropertyStore_SetValue(ps, &k_title, &v)) && SUCCEEDED(IPropertyStore_Commit(ps));
    if (wcslen(tip) < INFOTIPSIZE) IShellLinkW_SetDescription(l, tip);
    if (ps) IPropertyStore_Release(ps);
    if (ok) return l;
    IShellLinkW_Release(l);
    return NULL;
}

static bool jump_removed(IObjectArray *gone, const wchar_t *args) {
    UINT n = 0;
    if (gone) IObjectArray_GetCount(gone, &n);
    for (UINT i = 0; i < n; i++) {
        IShellLinkW *l = NULL;
        wchar_t have[2048] = L"";
        if (FAILED(IObjectArray_GetAt(gone, i, &IID_IShellLinkW, (void **)&l))) continue;
        IShellLinkW_GetArguments(l, have, 2048);
        IShellLinkW_Release(l);
        if (_wcsicmp(have, args) == 0) return true;
    }
    return false;
}

// Adds a group from title NUL path NUL pairs. Windows refuses a group that contains an item that the user removed.
static void jump_group(ICustomDestinationList *list, IObjectArray *gone, const wchar_t *name, const uint8_t *pairs, size_t n) {
    IObjectCollection *c = NULL;
    if (FAILED(CoCreateInstance(&CLSID_EnumerableObjectCollection, NULL, CLSCTX_INPROC_SERVER, &IID_IObjectCollection, (void **)&c))) return;
    UINT added = 0;
    for (size_t at = 0; at < n;) {
        size_t tn = strnlen((const char *)pairs + at, n - at);
        size_t p = at + tn + 1;
        if (p >= n) break;
        size_t pn = strnlen((const char *)pairs + p, n - p);
        wchar_t *title = widen(pairs + at, tn), *path = widen(pairs + p, pn);
        at = p + pn + 1;
        size_t len = path ? wcslen(path) : 0;
        wchar_t *args = calloc(len + 4, sizeof(wchar_t));
        if (title && len && args) {
            // A backslash before the closing quote would escape the quote, as in "C:\".
            swprintf_s(args, len + 4, L"\"%ls%ls\"", path, path[len - 1] == L'\\' ? L"\\" : L"");
            IShellLinkW *l = jump_removed(gone, args) ? NULL : jump_link(title, args, path);
            if (l) {
                if (SUCCEEDED(IObjectCollection_AddObject(c, (IUnknown *)l))) added++;
                IShellLinkW_Release(l);
            }
        }
        free(args);
        free(title);
        free(path);
    }
    IObjectArray *arr = NULL;
    // This also fails when the user told Windows not to show recent items. That failure causes no problem.
    if (added && SUCCEEDED(IObjectCollection_QueryInterface(c, &IID_IObjectArray, (void **)&arr))) {
        ICustomDestinationList_AppendCategory(list, name, arr);
        IObjectArray_Release(arr);
    }
    IObjectCollection_Release(c);
}

// Builds the menu again. `words` contains the names of the two groups, and the entry for a new window with its hint. Returns a blob with the arguments of the entries that the user removed from the menu, or 0.
uint64_t vein_jump(const uint8_t *favs, size_t fn, const uint8_t *recent, size_t rn, const uint8_t *words, size_t wn) {
    wchar_t name[4][80];
    widen_words(words, wn, name, 4);
    HRESULT init = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    ICustomDestinationList *list = NULL;
    IObjectArray *gone = NULL;
    Blob *b = NULL;
    UINT slots = 0;
    if (SUCCEEDED(CoCreateInstance(&CLSID_DestinationList, NULL, CLSCTX_INPROC_SERVER, &IID_ICustomDestinationList, (void **)&list)) &&
        SUCCEEDED(ICustomDestinationList_BeginList(list, &slots, &IID_IObjectArray, (void **)&gone))) {
        jump_group(list, gone, name[0], favs, fn);
        jump_group(list, gone, name[1], recent, rn);
        IObjectCollection *tasks = NULL;
        if (SUCCEEDED(CoCreateInstance(&CLSID_EnumerableObjectCollection, NULL, CLSCTX_INPROC_SERVER, &IID_IObjectCollection, (void **)&tasks))) {
            IShellLinkW *l = jump_link(name[2], L"", name[3]);
            IObjectArray *arr = NULL;
            if (l && SUCCEEDED(IObjectCollection_AddObject(tasks, (IUnknown *)l)) &&
                SUCCEEDED(IObjectCollection_QueryInterface(tasks, &IID_IObjectArray, (void **)&arr))) {
                ICustomDestinationList_AddUserTasks(list, arr);
                IObjectArray_Release(arr);
            }
            if (l) IShellLinkW_Release(l);
            IObjectCollection_Release(tasks);
        }
        UINT n = 0;
        if (SUCCEEDED(ICustomDestinationList_CommitList(list)) && gone) IObjectArray_GetCount(gone, &n);
        if (n) b = blob_new();
        for (UINT i = 0; b && i < n; i++) {
            IShellLinkW *l = NULL;
            wchar_t args[2048] = L"";
            if (FAILED(IObjectArray_GetAt(gone, i, &IID_IShellLinkW, (void **)&l))) continue;
            if (SUCCEEDED(IShellLinkW_GetArguments(l, args, 2048)) && args[0]) blob_put_wide(b, args);
            IShellLinkW_Release(l);
        }
    }
    if (gone) IObjectArray_Release(gone);
    if (list) ICustomDestinationList_Release(list);
    if (SUCCEEDED(init)) CoUninitialize();
    return (uint64_t)(uintptr_t)b;
}

