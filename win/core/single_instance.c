// One window for the folders that other launches and the taskbar send.
#include "vein_win.h"
#include <ole2.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define INBOX_CLASS L"VeinExplorerInbox"
#define INBOX_MAGIC 0x5645494Eu
#define OPEN_MARK L"VeinExplorerOpen" // packaging/windows/setup.iss waits until it does not exist

// The paths that other launches sent, with a NUL between them. Only the thread of the window uses them.
static Blob g_inbox;
static HWND g_inbox_hwnd;

static LRESULT CALLBACK inbox_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg != WM_COPYDATA) return DefWindowProcW(h, msg, wp, lp);
    const COPYDATASTRUCT *d = (const COPYDATASTRUCT *)lp;
    if (d->dwData != INBOX_MAGIC || !d->cbData || d->cbData > 128 * 1024 || d->cbData % sizeof(wchar_t)) return 0;
    const wchar_t *w = d->lpData;
    if (w[d->cbData / sizeof(wchar_t) - 1] != 0 || !blob_put_wide(&g_inbox, w)) return 0;
    if (g_hwnd) {
        if (IsIconic(g_hwnd)) ShowWindow(g_hwnd, SW_RESTORE);
        SetForegroundWindow(g_hwnd);
    }
    vein_wake();
    return 1;
}

static HWND inbox_find(void) { return FindWindowExW(HWND_MESSAGE, NULL, INBOX_CLASS, NULL); }

uint32_t vein_running(void) { return inbox_find() != NULL; }

// Sends a folder to the window that is already open. Returns 0 if there is no window to receive it.
uint32_t vein_hand_over(const uint8_t *path, size_t n) {
    HWND to = inbox_find();
    wchar_t *w = to ? widen(path, n) : NULL;
    if (!w) return 0;
    // Relative paths are correct only in this process.
    DWORD cap = GetFullPathNameW(w, 0, NULL, NULL);
    wchar_t *full = cap ? calloc(cap, sizeof(wchar_t)) : NULL;
    DWORD_PTR took = 0;
    if (full && GetFullPathNameW(w, cap, full, NULL)) {
        DWORD pid = 0;
        GetWindowThreadProcessId(to, &pid);
        AllowSetForegroundWindow(pid);
        COPYDATASTRUCT d = {INBOX_MAGIC, (DWORD)((wcslen(full) + 1) * sizeof(wchar_t)), full};
        if (!SendMessageTimeoutW(to, WM_COPYDATA, 0, (LPARAM)&d, SMTO_ABORTIFHUNG, 3000, &took)) took = 0;
    }
    free(full);
    free(w);
    return took == 1;
}

uint64_t vein_inbox_take(void) {
    if (!g_inbox.len) return 0;
    Blob *b = blob_new();
    if (!b) return 0;
    *b = g_inbox;
    memset(&g_inbox, 0, sizeof g_inbox);
    return (uint64_t)(uintptr_t)b;
}

// Call this after the main window exists. An earlier window sets the scaling mode before the
// toolkit can set it.
void inbox_start(void) {
    CreateMutexW(NULL, FALSE, OPEN_MARK); // each window has its own, and Windows removes it when the program ends
    if (inbox_find()) return;
    WNDCLASSW wc = {.lpfnWndProc = inbox_proc, .hInstance = GetModuleHandleW(NULL), .lpszClassName = INBOX_CLASS};
    RegisterClassW(&wc);
    g_inbox_hwnd = CreateWindowExW(0, INBOX_CLASS, NULL, 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, wc.hInstance, NULL);
}

void inbox_stop(void) {
    if (g_inbox_hwnd) DestroyWindow(g_inbox_hwnd);
    g_inbox_hwnd = NULL;
}
