// Files on the clipboard, and the drag of files out of the window.
#include "../core/vein_win.h"
#include <ole2.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// The name that Windows gives to a file. Files of one folder are usually together, thus the code keeps
// the folder of
// the last file. With this, 20,000 names take a fifth of the time.
typedef struct { wchar_t *path; PIDLIST_ABSOLUTE id; IShellFolder *folder; } LastFolder;

static void forget_folder(LastFolder *last) {
    if (last->folder) IShellFolder_Release(last->folder);
    ILFree(last->id);
    free(last->path);
    *last = (LastFolder){0};
}

static PIDLIST_ABSOLUTE id_of(LastFolder *last, wchar_t *path) {
    wchar_t *name = wcsrchr(path, L'\\');
    // A drive has no parent folder to ask.
    if (!name || !name[1]) return ILCreateFromPathW(path);
    *name++ = 0;
    if (!last->path || wcscmp(last->path, path)) {
        forget_folder(last);
        last->path = _wcsdup(path);
        // Add the backslash, because C: alone is not the root of the drive.
        name[-1] = L'\\';
        wchar_t first = *name;
        *name = 0;
        last->id = ILCreateFromPathW(path);
        *name = first;
        if (last->id) SHBindToObject(NULL, last->id, NULL, &IID_IShellFolder, (void **)&last->folder);
    }
    name[-1] = L'\\';
    PIDLIST_RELATIVE child = NULL;
    if (!last->folder || FAILED(IShellFolder_ParseDisplayName(last->folder, NULL, NULL, name, NULL, &child, NULL))) return ILCreateFromPathW(path);
    PIDLIST_ABSOLUTE id = ILCombine(last->id, child);
    ILFree(child);
    return id;
}

IDataObject *data_object(const uint8_t *list, size_t n) {
    size_t count = 0, cap = 16;
    PIDLIST_ABSOLUTE *ids = malloc(cap * sizeof *ids);
    IDataObject *out = NULL;
    LastFolder last = {0};
    for (size_t i = 0; ids && i < n;) {
        size_t len = strnlen((const char *)list + i, n - i);
        wchar_t *w = widen(list + i, len);
        PIDLIST_ABSOLUTE id = w ? id_of(&last, w) : NULL;
        free(w);
        if (id) {
            if (count == cap) {
                PIDLIST_ABSOLUTE *grown = realloc(ids, cap * 2 * sizeof *ids);
                if (!grown) { ILFree(id); break; }
                ids = grown;
                cap *= 2;
            }
            ids[count++] = id;
        }
        i += len + 1;
    }
    forget_folder(&last);
    IShellItemArray *arr = NULL;
    if (count && SUCCEEDED(SHCreateShellItemArrayFromIDLists((UINT)count, (PCIDLIST_ABSOLUTE_ARRAY)ids, &arr))) {
        IShellItemArray_BindToHandler(arr, NULL, &BHID_DataObject, &IID_IDataObject, (void **)&out);
        IShellItemArray_Release(arr);
    }
    for (size_t i = 0; i < count; i++) ILFree(ids[i]);
    free(ids);
    return out;
}

static CLIPFORMAT drop_effect_format(void) { return (CLIPFORMAT)RegisterClipboardFormatW(CFSTR_PREFERREDDROPEFFECT); }

// The list of files in the format that all programs accept: a header and then the paths, with an empty path at the end.
static HGLOBAL drop_files(const uint8_t *list, size_t n) {
    int chars = MultiByteToWideChar(CP_UTF8, 0, (const char *)list, (int)n, NULL, 0);
    if (chars <= 0) return NULL;
    // The memory is zero, which ends the last path and the list.
    HGLOBAL memory = GlobalAlloc(GHND, sizeof(DROPFILES) + ((size_t)chars + 2) * sizeof(wchar_t));
    DROPFILES *drop = memory ? GlobalLock(memory) : NULL;
    if (!drop) return NULL;
    drop->pFiles = sizeof *drop;
    drop->fWide = TRUE;
    MultiByteToWideChar(CP_UTF8, 0, (const char *)list, (int)n, (wchar_t *)(drop + 1), chars);
    GlobalUnlock(memory);
    return memory;
}

static HGLOBAL drop_effect(DWORD effect) {
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, sizeof effect);
    DWORD *p = memory ? GlobalLock(memory) : NULL;
    if (!p) return NULL;
    *p = effect;
    GlobalUnlock(memory);
    return memory;
}

// A different program can use the clipboard at this moment, thus the code tries again a few times.
static bool open_clipboard(void) {
    enum { TRIES = 10, PAUSE_MS = 10 };
    for (int i = 0; i < TRIES; i++) {
        if (OpenClipboard(g_hwnd)) return true;
        Sleep(PAUSE_MS);
    }
    return false;
}

// The clipboard owns the data that it accepts. If it refuses the data, this code must free it.
static bool hand_over(UINT format, HGLOBAL memory) {
    if (memory && SetClipboardData(format, memory)) return true;
    if (memory) GlobalFree(memory);
    return false;
}

// Only the list of files, and if they move. The data object of Windows also makes all
// other formats immediately, which blocks the window for 11 seconds with 20,000 files.
uint32_t vein_clip_set(const uint8_t *list, size_t n, uint32_t cut) {
    if (!open_clipboard()) return 1;
    EmptyClipboard();
    bool set = hand_over(CF_HDROP, drop_files(list, n));
    if (set) hand_over((UINT)drop_effect_format(), drop_effect(cut ? DROPEFFECT_MOVE : DROPEFFECT_COPY | DROPEFFECT_LINK));
    CloseClipboard();
    return set ? 0 : 1;
}

// DragQueryFile reads the list from its start for each file, which takes 4 seconds with 20,000 files.
// Thus, this code reads the usual kind of list in one pass.
static bool put_wide_list(Blob *b, HANDLE handle) {
    const DROPFILES *drop = GlobalLock(handle);
    if (!drop) return false;
    bool wide = drop->fWide;
    const wchar_t *path = (const wchar_t *)((const uint8_t *)drop + drop->pFiles);
    const wchar_t *end = (const wchar_t *)((const uint8_t *)drop + GlobalSize(handle));
    while (wide && path < end && *path) {
        size_t len = wcsnlen(path, (size_t)(end - path));
        if (path + len == end) break; // incomplete data: this path has no end
        blob_put_wide(b, path);
        path += len + 1;
    }
    GlobalUnlock(handle);
    return wide;
}

void put_hdrop(Blob *b, HANDLE handle) {
    if (put_wide_list(b, handle)) return;
    HDROP drop = handle;
    UINT count = DragQueryFileW(drop, 0xFFFFFFFF, NULL, 0);
    for (UINT i = 0; i < count; i++) {
        UINT len = DragQueryFileW(drop, i, NULL, 0);
        wchar_t *w = calloc((size_t)len + 1, sizeof(wchar_t));
        if (w && DragQueryFileW(drop, i, w, len + 1)) blob_put_wide(b, w);
        free(w);
    }
}

// u8 cut, then the paths. 0 when the clipboard contains no files.
uint64_t vein_clip_get(void) {
    if (!IsClipboardFormatAvailable(CF_HDROP) || !OpenClipboard(g_hwnd)) return 0;
    Blob *b = blob_new();
    uint8_t cut = 0;
    HANDLE fx = GetClipboardData(drop_effect_format());
    DWORD *p = fx ? GlobalLock(fx) : NULL;
    if (p) {
        cut = (*p & DROPEFFECT_MOVE) ? 1 : 0;
        GlobalUnlock(fx);
    }
    HANDLE h = GetClipboardData(CF_HDROP);
    if (b) blob_put(b, &cut, 1);
    if (b && h) put_hdrop(b, h);
    CloseClipboard();
    return (uint64_t)(uintptr_t)b;
}

void vein_clip_clear(void) { OleSetClipboard(NULL); }

// Runs the modal OLE drag. The pointer must already be down on the window of the UI thread. Returns
// 0
// if the user dropped the files or canceled the drag. If not, returns the error.
uint32_t vein_drag_out(const uint8_t *list, size_t n) {
    // OLE counts these calls for each thread. Thus, a second call causes no problem, and it corrects a failed start.
    HRESULT init = OleInitialize(NULL);
    if (FAILED(init)) return (uint32_t)init;
    HRESULT hr = E_FAIL;
    IDataObject *d = data_object(list, n);
    if (d) {
        ReleaseCapture();
        DWORD effect = 0;
        hr = SHDoDragDrop(g_hwnd, d, NULL, DROPEFFECT_COPY | DROPEFFECT_MOVE | DROPEFFECT_LINK, &effect);
        IDataObject_Release(d);
        // The drag removed the button release. Thus, send the window a release that matches its press.
        if (g_hwnd) PostMessageW(g_hwnd, WM_LBUTTONUP, 0, MAKELPARAM(-1, -1));
    }
    OleUninitialize();
    return SUCCEEDED(hr) ? 0 : (uint32_t)hr;
}

static bool held(int key) { return (GetAsyncKeyState(key) & 0x8000) != 0; }

// Tells if a drag leaves this window: 0 no, 1 yes, 2 the user released the button in a different
// place.
// Alt and the Windows key also count as a drag that leaves. When a different window is in front,
// Windows does not
// let this window start a drag.
uint32_t vein_drag_leaving(void) {
    POINT p;
    if (!g_hwnd || !GetCursorPos(&p)) return 0;
    HWND w = WindowFromPoint(p);
    // The window of a different program counts also where it is on top of ours.
    bool outside = !w || GetAncestor(w, GA_ROOT) != GetAncestor(g_hwnd, GA_ROOT);
    bool switching = held(VK_MENU) || held(VK_LWIN) || held(VK_RWIN);
    if (!outside && !switching) return 0;
    return held(GetSystemMetrics(SM_SWAPBUTTON) ? VK_RBUTTON : VK_LBUTTON) ? 1 : outside ? 2 : 0;
}

