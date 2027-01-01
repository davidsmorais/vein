// The code that all other C files here use: text and blobs, error codes, the signal that wakes the
// window, and its
// start and end. The C code does the work that Blood cannot do directly: COM objects, callbacks and
// threads of its own. All strings between the two are UTF-8. A NUL separates the paths in a list.
#include "vein_win.h"
#include <ole2.h>
#include <stdlib.h>
#include <string.h>

// The `ui` package of Blood supplies this. It is linked into the same program.
extern uint64_t blood_ui_post_event(uint64_t host, uint64_t kind, uint64_t mods, int64_t a, int64_t b);
extern void *ui_win_hwnd_for_host(uint64_t host);

#define EV_HOTKEY 11u
#define WAKE_ID 77

static uint64_t g_host;
HWND g_hwnd;
static volatile LONG g_wake_pending;

bool blob_put(Blob *b, const void *src, size_t n) {
    if (b->len + n > b->cap) {
        size_t cap = b->cap ? b->cap * 2 : 4096;
        while (cap < b->len + n) cap *= 2;
        uint8_t *p = realloc(b->data, cap);
        if (!p) return false;
        b->data = p;
        b->cap = cap;
    }
    if (n) memcpy(b->data + b->len, src, n);
    b->len += n;
    return true;
}

bool blob_put_wide(Blob *b, const wchar_t *w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL);
    if (n <= 0) return false;
    char *tmp = malloc((size_t)n);
    if (!tmp) return false;
    WideCharToMultiByte(CP_UTF8, 0, w, -1, tmp, n, NULL, NULL);
    bool ok = blob_put(b, tmp, (size_t)n); // keeps the NUL as the separator
    free(tmp);
    return ok;
}

Blob *blob_new(void) { return calloc(1, sizeof(Blob)); }

void blob_drop(Blob *b) {
    if (!b) return;
    free(b->data);
    free(b);
}

uint64_t vein_blob_len(uint64_t h) { return h ? ((Blob *)(uintptr_t)h)->len : 0; }

// Copies the contents of the blob and frees it.
void vein_blob_take(uint64_t h, uint8_t *out, size_t cap) {
    Blob *b = (Blob *)(uintptr_t)h;
    if (!b) return;
    size_t n = b->len < cap ? b->len : cap;
    if (n) memcpy(out, b->data, n);
    blob_drop(b);
}

wchar_t *widen(const uint8_t *s, size_t n) {
    int wn = n ? MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, (const char *)s, (int)n, NULL, 0) : 0;
    if (n && wn <= 0) return NULL;
    wchar_t *w = calloc((size_t)wn + 1, sizeof(wchar_t));
    if (w && wn) MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, (const char *)s, (int)n, w, wn);
    return w;
}

void widen_words(const uint8_t *s, size_t n, wchar_t (*out)[80], size_t count) {
    size_t at = 0;
    for (size_t i = 0; i < count; i++) {
        size_t len = at < n ? strnlen((const char *)s + at, n - at) : 0;
        wchar_t *w = widen(s + (at < n ? at : 0), len);
        wcsncpy_s(out[i], 80, w ? w : L"", _TRUNCATE);
        free(w);
        at += len + 1;
    }
}

// The same as widen, but adds the \\?\ prefix when it is necessary. This prefix removes the 260 character limit.
wchar_t *widen_path(const uint8_t *s, size_t n) {
    wchar_t *w = widen(s, n);
    if (!w) return NULL;
    size_t len = wcslen(w);
    if (len < 240 || wcsncmp(w, L"\\\\?\\", 4) == 0) return w;
    bool unc = w[0] == L'\\' && w[1] == L'\\';
    const wchar_t *pre = unc ? L"\\\\?\\UNC\\" : L"\\\\?\\";
    const wchar_t *rest = unc ? w + 2 : w;
    size_t cap = wcslen(pre) + wcslen(rest) + 1;
    wchar_t *out = calloc(cap, sizeof(wchar_t));
    if (out) {
        wcscpy_s(out, cap, pre);
        wcscat_s(out, cap, rest);
    }
    free(w);
    return out;
}

// The Win32 codes for which the Blood code has text in error_text, mapped to the errno
// constants in errors.blood. ERROR_NOT_SAME_DEVICE 17 is EXDEV 18 there.
// transfer.blood uses that value to change to copy+delete.
uint32_t blood_err(uint32_t e) {
    switch (e) {
        case 0: return 0;
        case ERROR_FILE_NOT_FOUND: case ERROR_PATH_NOT_FOUND: return 2;
        case ERROR_ACCESS_DENIED: return 13;
        case ERROR_SHARING_VIOLATION: case ERROR_LOCK_VIOLATION: return 16;
        case ERROR_ALREADY_EXISTS: case ERROR_FILE_EXISTS: return 17;
        case ERROR_NOT_SAME_DEVICE: return 18;
        case ERROR_INVALID_NAME: case ERROR_BAD_PATHNAME: return 22;
        case ERROR_SEM_TIMEOUT: case ERROR_BAD_NETPATH: case ERROR_NETWORK_UNREACHABLE: case ERROR_HOST_UNREACHABLE: return 110;
        case ERROR_HANDLE_DISK_FULL: case ERROR_DISK_FULL: return 28;
        case ERROR_FILENAME_EXCED_RANGE: return 36;
        case ERROR_DIR_NOT_EMPTY: return 39;
        case ERROR_CANCELLED: case ERROR_REQUEST_ABORTED: case ERROR_NO_ASSOCIATION: return e;
        // These values do not overlap the errno values, which have a different meaning.
        default: return e < 100000 ? 100000 + e : e;
    }
}

void vein_wake(void) {
    if (g_host && InterlockedExchange(&g_wake_pending, 1) == 0)
        blood_ui_post_event(g_host, EV_HOTKEY, 0, WAKE_ID, 0);
}

void vein_wake_ack(void) { InterlockedExchange(&g_wake_pending, 0); }

uint32_t vein_start(uint64_t host) {
    g_host = host;
    g_hwnd = (HWND)ui_win_hwnd_for_host(host);
    watch_start();
    // A picker is open only for a short time, thus other programs never send folders to it.
    if (!g_picking) inbox_start();
    if (!g_hwnd) return 1;
    if (FAILED(OleInitialize(NULL))) return 2;
    return SUCCEEDED(RegisterDragDrop(g_hwnd, drop_target())) ? 0 : 3;
}

void vein_stop(void) {
    inbox_stop();
    if (g_hwnd) RevokeDragDrop(g_hwnd);
    g_host = 0;
    watch_stop();
}
