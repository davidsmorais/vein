// Reads a copy back from the drive and compares it with its original.
#include "copy.h"
#include <string.h>

#define CHUNK (1024 * 1024) // a full number of sectors on all drives, which reads without the cache must have

// Opens the file so that the bytes come from the drive, and not from the memory of Windows.
static HANDLE open_past_cache(const wchar_t *path) {
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_NO_BUFFERING | FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    // Some network drives cannot do that.
    return f != INVALID_HANDLE_VALUE ? f : CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
}

// Fills `into` up to the end of the file, for all sizes of a single read.
static bool read_chunk(HANDLE f, uint8_t *into, DWORD *got) {
    *got = 0;
    for (DWORD n; *got < CHUNK; *got += n) {
        if (!ReadFile(f, into + *got, CHUNK - *got, &n, NULL)) return GetLastError() == ERROR_HANDLE_EOF;
        if (!n) break;
        // Only the end of a file is not a full number of sectors, and there is no data to read after it.
        if (n % 512) { *got += n; break; }
    }
    return true;
}

static uint32_t compare(HANDLE a, HANDLE b, uint8_t *both) {
    for (;;) {
        DWORD x, y;
        if (vein_cancelled()) return blood_err(ERROR_REQUEST_ABORTED);
        if (!read_chunk(a, both, &x) || !read_chunk(b, both + CHUNK, &y)) return blood_err(GetLastError());
        if (x != y || memcmp(both, both + CHUNK, x)) return COPY_DIFFERS;
        add_checked(x);
        if (x < CHUNK) return 0;
    }
}

// Returns 0 when `to` contains the same bytes as `from`. If not, removes `to`.
uint32_t verify_copy(const wchar_t *from, const wchar_t *to) {
    DWORD attrs = GetFileAttributesW(to);
    // A link has no bytes of its own.
    if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_REPARSE_POINT)) return 0;
    HANDLE a = CreateFileW(from, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    HANDLE b = open_past_cache(to);
    uint8_t *both = VirtualAlloc(NULL, 2 * CHUNK, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    uint32_t err = a == INVALID_HANDLE_VALUE || b == INVALID_HANDLE_VALUE || !both ? blood_err(GetLastError()) : compare(a, b, both);
    if (a != INVALID_HANDLE_VALUE) CloseHandle(a);
    if (b != INVALID_HANDLE_VALUE) CloseHandle(b);
    if (both) VirtualFree(both, 0, MEM_RELEASE);
    if (err) {
        if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_READONLY)) SetFileAttributesW(to, attrs & ~(DWORD)FILE_ATTRIBUTE_READONLY);
        DeleteFileW(to);
    }
    return err;
}
