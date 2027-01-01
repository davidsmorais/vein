// The first bytes of a file, for a look at its contents.
#include "../core/vein_win.h"
#include <stdlib.h>

#ifndef FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS
#define FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS 0x00400000
#endif

// Empty for a file that is only online, because a read would download the file.
uint64_t vein_read_head(const uint8_t *path, size_t n, uint32_t most) {
    Blob *b = blob_new();
    wchar_t *w = widen_path(path, n);
    DWORD attrs = w ? GetFileAttributesW(w) : INVALID_FILE_ATTRIBUTES;
    if (b && attrs != INVALID_FILE_ATTRIBUTES && !(attrs & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_OFFLINE | FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS))) {
        HANDLE h = CreateFileW(w, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
        uint8_t *buf = h != INVALID_HANDLE_VALUE ? malloc(most) : NULL;
        DWORD got = 0;
        if (buf && ReadFile(h, buf, most, &got, NULL)) blob_put(b, buf, got);
        free(buf);
        if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
    }
    free(w);
    return (uint64_t)(uintptr_t)b;
}
