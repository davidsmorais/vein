// Connecting folders of other computers as drives, and taking them off again. Shared folders go
// through Windows itself (share.c); SSH and FTP through rclone (mount.c).
#include "network.h"
#include <stdlib.h>

// The next of the texts that each end in a NUL, as far as it fits in `out`.
static void next_text(const uint8_t **at, const uint8_t *end, wchar_t *out, size_t cap) {
    size_t n = strnlen((const char *)*at, (size_t)(end - *at));
    wchar_t *w = widen(*at, n);
    wcsncpy_s(out, cap, w ? w : L"", _TRUNCATE);
    free(w);
    *at += n;
    if (*at < end) ++*at;
}

// The last letter that no drive has, as the first ones belong to disks that come and go.
bool free_letter(wchar_t *letter) {
    DWORD taken = GetLogicalDrives();
    for (int i = 25; i > 2; i--) if (!(taken >> i & 1)) { *letter = (wchar_t)(L'A' + i); return true; }
    return false;
}

// One bit for each kind of connection that works on this computer.
uint32_t vein_net_kinds(void) {
    return (shares_here() ? 1u << NET_SHARE : 0) | (mounts_here() ? 1u << NET_SSH | 1u << NET_FTP : 0);
}

// `request` holds host, port, user, path, trusted fingerprints, and the title and message of the
// question for a password. Answers u32 outcome, u32 code, text NUL.
uint64_t vein_net_connect(uint32_t kind, const uint8_t *request, size_t n) {
    Blob *b = blob_new();
    NetAsk *ask = calloc(1, sizeof *ask);
    NetAnswer *answer = calloc(1, sizeof *answer);
    if (b && ask && answer) {
        const uint8_t *at = request, *end = request + n;
        wchar_t port[8];
        ask->kind = (int)kind;
        next_text(&at, end, ask->host, 256);
        next_text(&at, end, port, 8);
        ask->port = (unsigned)_wtoi(port);
        next_text(&at, end, ask->user, 128);
        next_text(&at, end, ask->path, 1024);
        next_text(&at, end, ask->trusted, NET_TEXT);
        next_text(&at, end, ask->title, 128);
        next_text(&at, end, ask->message, 512);
        answer->outcome = NET_REFUSED;
        if (kind == NET_SHARE) share_connect(ask, answer); else mount_connect(ask, answer);
        blob_put(b, &answer->outcome, 4);
        blob_put(b, &answer->code, 4);
        blob_put_wide(b, answer->text);
    }
    free(ask);
    free(answer);
    return (uint64_t)(uintptr_t)b;
}

// `path` is the root of a drive that was connected here or by Windows.
uint32_t vein_net_disconnect(const uint8_t *path, size_t n) {
    if (!n) return blood_err(ERROR_INVALID_NAME);
    wchar_t letter = (wchar_t)(path[0] & ~32);
    wchar_t name[128];
    return mount_name(letter, name, 128) ? mount_end(letter) : share_end(letter);
}
