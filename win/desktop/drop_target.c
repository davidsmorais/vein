// The files that the user drags in from other programs.
#include "../core/vein_win.h"
#include <ole2.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// phase: 0 nothing new, 1 the pointer hovers, 2 it left, 3 dropped. effect: 0 let the app select, 1 copy, 2 move.
typedef struct DropState { int32_t phase, x, y, effect; } DropState;
static DropState g_drop;
static Blob *g_drop_paths;
static volatile LONG g_drop_ok = 1;
static bool g_drop_files;

static HRESULT STDMETHODCALLTYPE dt_qi(IDropTarget *t, REFIID id, void **out) {
    if (IsEqualIID(id, &IID_IUnknown) || IsEqualIID(id, &IID_IDropTarget)) { *out = t; return S_OK; }
    *out = NULL;
    return E_NOINTERFACE;
}
static ULONG STDMETHODCALLTYPE dt_ref(IDropTarget *t) { (void)t; return 1; }

static void drop_at(POINTL pt, DWORD keys, int32_t phase) {
    POINT p = {pt.x, pt.y};
    ScreenToClient(g_hwnd, &p);
    double scale = (double)GetDpiForWindow(g_hwnd) / 96.0;
    g_drop.x = (int32_t)(p.x / scale);
    g_drop.y = (int32_t)(p.y / scale);
    g_drop.effect = (keys & MK_CONTROL) ? 1 : (keys & MK_SHIFT) ? 2 : 0;
    g_drop.phase = phase;
    vein_wake();
}

static DWORD drop_cursor(DWORD keys, DWORD allowed) {
    if (!g_drop_files || !g_drop_ok) return DROPEFFECT_NONE;
    if ((keys & MK_SHIFT) && (allowed & DROPEFFECT_MOVE)) return DROPEFFECT_MOVE;
    if (allowed & DROPEFFECT_COPY) return DROPEFFECT_COPY;
    return allowed & DROPEFFECT_MOVE;
}

static HRESULT STDMETHODCALLTYPE dt_enter(IDropTarget *t, IDataObject *d, DWORD keys, POINTL pt, DWORD *fx) {
    (void)t;
    FORMATETC f = {CF_HDROP, NULL, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
    g_drop_files = IDataObject_QueryGetData(d, &f) == S_OK;
    if (g_drop_files) drop_at(pt, keys, 1);
    *fx = drop_cursor(keys, *fx);
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE dt_over(IDropTarget *t, DWORD keys, POINTL pt, DWORD *fx) {
    (void)t;
    if (g_drop_files) drop_at(pt, keys, 1);
    *fx = drop_cursor(keys, *fx);
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE dt_leave(IDropTarget *t) {
    (void)t;
    if (g_drop_files) { g_drop.phase = 2; vein_wake(); }
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE dt_drop(IDropTarget *t, IDataObject *d, DWORD keys, POINTL pt, DWORD *fx) {
    (void)t;
    FORMATETC f = {CF_HDROP, NULL, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
    STGMEDIUM m = {0};
    if (g_drop_files && IDataObject_GetData(d, &f, &m) == S_OK) {
        Blob *b = blob_new();
        if (b) put_hdrop(b, m.hGlobal);
        ReleaseStgMedium(&m);
        blob_drop(g_drop_paths);
        g_drop_paths = b;
        drop_at(pt, keys, 3);
    }
    // Always NONE, because VeinExplorer does the moves itself. The answer MOVE would also tell
    // the source program to delete the originals.
    *fx = DROPEFFECT_NONE;
    return S_OK;
}

static IDropTargetVtbl g_drop_vtbl = {dt_qi, dt_ref, dt_ref, dt_enter, dt_over, dt_leave, dt_drop};
static IDropTarget g_drop_target = {&g_drop_vtbl};

// Reads and clears the latest drop state as {phase, x, y, effect}.
void vein_drop_poll(int32_t *out, size_t n) {
    if (n < 4) return;
    out[0] = g_drop.phase;
    out[1] = g_drop.x;
    out[2] = g_drop.y;
    out[3] = g_drop.effect;
    g_drop.phase = 0;
}
uint64_t vein_drop_take(void) {
    Blob *b = g_drop_paths;
    g_drop_paths = NULL;
    return (uint64_t)(uintptr_t)b;
}
void vein_drop_allow(uint32_t ok) { InterlockedExchange(&g_drop_ok, ok ? 1 : 0); }

IDropTarget *drop_target(void) { return &g_drop_target; }
