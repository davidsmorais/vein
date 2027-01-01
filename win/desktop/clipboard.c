// Files on the clipboard, and dragging them out of the window.
#include "../core/vein_win.h"
#include <ole2.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

IDataObject *data_object(const uint8_t *list, size_t n) {
    size_t count = 0, cap = 16;
    PIDLIST_ABSOLUTE *ids = malloc(cap * sizeof *ids);
    IDataObject *out = NULL;
    for (size_t i = 0; ids && i < n;) {
        size_t len = strnlen((const char *)list + i, n - i);
        wchar_t *w = widen(list + i, len);
        PIDLIST_ABSOLUTE id = w ? ILCreateFromPathW(w) : NULL;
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

uint32_t vein_clip_set(const uint8_t *list, size_t n, uint32_t cut) {
    IDataObject *d = data_object(list, n);
    if (!d) return 1;
    HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, sizeof(DWORD));
    if (g) {
        DWORD *p = GlobalLock(g);
        *p = cut ? DROPEFFECT_MOVE : (DROPEFFECT_COPY | DROPEFFECT_LINK);
        GlobalUnlock(g);
        FORMATETC f = {drop_effect_format(), NULL, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
        STGMEDIUM m = {.tymed = TYMED_HGLOBAL, .hGlobal = g};
        if (FAILED(IDataObject_SetData(d, &f, &m, TRUE))) GlobalFree(g);
    }
    HRESULT hr = OleSetClipboard(d);
    if (SUCCEEDED(hr)) hr = OleFlushClipboard();
    IDataObject_Release(d);
    return SUCCEEDED(hr) ? 0 : 1;
}

void put_hdrop(Blob *b, HANDLE handle) {
    HDROP drop = handle;
    UINT count = DragQueryFileW(drop, 0xFFFFFFFF, NULL, 0);
    for (UINT i = 0; i < count; i++) {
        UINT len = DragQueryFileW(drop, i, NULL, 0);
        wchar_t *w = calloc((size_t)len + 1, sizeof(wchar_t));
        if (w && DragQueryFileW(drop, i, w, len + 1)) blob_put_wide(b, w);
        free(w);
    }
}

// u8 cut, then the paths. 0 when the clipboard holds no files.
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

// Runs the modal OLE drag. The pointer must already be down on the UI thread's window. Answers 0
// when the files were dropped or the drag was cancelled, else the error.
uint32_t vein_drag_out(const uint8_t *list, size_t n) {
    // OLE counts these calls per thread, so asking again is harmless and covers a failed start.
    HRESULT init = OleInitialize(NULL);
    if (FAILED(init)) return (uint32_t)init;
    HRESULT hr = E_FAIL;
    IDataObject *d = data_object(list, n);
    if (d) {
        ReleaseCapture();
        DWORD effect = 0;
        hr = SHDoDragDrop(g_hwnd, d, NULL, DROPEFFECT_COPY | DROPEFFECT_MOVE | DROPEFFECT_LINK, &effect);
        IDataObject_Release(d);
        // The drag swallowed the button release, so hand the window one it can match to its press.
        if (g_hwnd) PostMessageW(g_hwnd, WM_LBUTTONUP, 0, MAKELPARAM(-1, -1));
    }
    OleUninitialize();
    return SUCCEEDED(hr) ? 0 : (uint32_t)hr;
}

static bool held(int key) { return (GetAsyncKeyState(key) & 0x8000) != 0; }

// Whether a drag is leaving this window: 0 no, 1 yes, 2 the button was let go somewhere else.
// Alt and the Windows key count as leaving, because once another window is in front Windows no
// longer lets this one start a drag.
uint32_t vein_drag_leaving(void) {
    POINT p;
    if (!g_hwnd || !GetCursorPos(&p)) return 0;
    HWND w = WindowFromPoint(p);
    // Another program's window counts even where it overlaps ours.
    bool outside = !w || GetAncestor(w, GA_ROOT) != GetAncestor(g_hwnd, GA_ROOT);
    bool switching = held(VK_MENU) || held(VK_LWIN) || held(VK_RWIN);
    if (!outside && !switching) return 0;
    return held(GetSystemMetrics(SM_SWAPBUTTON) ? VK_RBUTTON : VK_LBUTTON) ? 1 : outside ? 2 : 0;
}

