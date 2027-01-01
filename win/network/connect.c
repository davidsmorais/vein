// Connects folders of other computers as drives, and disconnects them. Shared folders use Windows
// itself (share.c). SFTP, WebDAV and FTP use rclone (mount.c).
#include "network.h"
#include <stdlib.h>

// Reads the next text from a list with a NUL after each text. Cuts the text if `out` is too small.
static void next_text(const uint8_t **at, const uint8_t *end, wchar_t *out, size_t cap) {
    size_t n = strnlen((const char *)*at, (size_t)(end - *at));
    wchar_t *w = widen(*at, n);
    wcsncpy_s(out, cap, w ? w : L"", _TRUNCATE);
    if (w) SecureZeroMemory(w, wcslen(w) * sizeof *w);
    free(w);
    *at += n;
    if (*at < end) ++*at;
}

// The letters of the current drives, and of the drives that Windows will connect again when they answer.
static uint32_t letters_taken(void) {
    uint32_t taken = GetLogicalDrives();
    HKEY remembered;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Network", 0, KEY_READ, &remembered)) return taken;
    wchar_t name[8];
    for (DWORD i = 0, n = 8; RegEnumKeyExW(remembered, i, name, &n, NULL, NULL, NULL, NULL) == ERROR_SUCCESS; i++, n = 8) {
        unsigned at = (unsigned)((name[0] | 32) - L'a');
        if (at < 26 && !name[1]) taken |= 1u << at;
    }
    RegCloseKey(remembered);
    return taken;
}

// One bit for each letter from C that a new drive can have.
uint32_t vein_net_letters(void) { return ~letters_taken() & 0x3FFFFFCu; }

bool letter_free(wchar_t letter) { return letter >= L'A' && letter <= L'Z' && (vein_net_letters() >> (letter - L'A') & 1); }

// One bit for each type of connection that operates on this computer.
uint32_t vein_net_kinds(void) {
    return NET_KEEPS_PASSWORDS | (shares_here() ? 1u << NET_SHARE : 0) | (mounts_here() ? 1u << NET_SSH | 1u << NET_DAV | 1u << NET_FTP : 0);
}

// Must agree with `packed` in src/workers/network_lane.blood. The caller must wipe and free it.
static NetAsk *read_ask(uint32_t kind, const uint8_t *request, size_t n) {
    NetAsk *ask = calloc(1, sizeof *ask);
    if (!ask) return NULL;
    const uint8_t *at = request, *end = request + n;
    wchar_t port[8], letter[4], remember[4];
    ask->kind = (int)kind;
    next_text(&at, end, ask->host, 256);
    next_text(&at, end, port, 8);
    ask->port = (unsigned)_wtoi(port);
    next_text(&at, end, ask->user, 128);
    next_text(&at, end, ask->path, 1024);
    next_text(&at, end, ask->trusted, NET_TEXT);
    next_text(&at, end, letter, 4);
    ask->letter = letter[0];
    next_text(&at, end, ask->password, 512);
    next_text(&at, end, ask->key_file, MAX_PATH);
    next_text(&at, end, remember, 4);
    ask->remember = remember[0] != 0;
    return ask;
}

static void drop_ask(NetAsk *ask) {
    if (ask) SecureZeroMemory(ask, sizeof *ask);
    free(ask);
}

// Returns u32 outcome, u32 code, text NUL.
uint64_t vein_net_connect(uint32_t kind, const uint8_t *request, size_t n) {
    Blob *b = blob_new();
    NetAsk *ask = kind <= NET_FTP ? read_ask(kind, request, n) : NULL;
    NetAnswer *answer = calloc(1, sizeof *answer);
    if (b && ask && answer) {
        answer->outcome = NET_REFUSED;
        if (ask->letter && !letter_free(ask->letter)) answer->code = blood_err(ERROR_ALREADY_ASSIGNED);
        else if (kind == NET_SHARE) share_connect(ask, answer);
        else mount_connect(ask, answer);
        // Keep only a password that the server accepted.
        if (answer->outcome == NET_READY && ask->remember && ask->password[0]) credential_keep(ask, ask->password);
        blob_put(b, &answer->outcome, 4);
        blob_put(b, &answer->code, 4);
        blob_put_wide(b, answer->text);
    }
    drop_ask(ask);
    free(answer);
    return (uint64_t)(uintptr_t)b;
}

void vein_net_forget(uint32_t kind, const uint8_t *request, size_t n) {
    NetAsk *ask = kind <= NET_FTP ? read_ask(kind, request, n) : NULL;
    if (ask) credential_forget(ask);
    drop_ask(ask);
}

// `path` is the root of a drive, or the address of a shared folder without a drive. VeinExplorer or
// Windows connected it.
uint32_t vein_net_disconnect(const uint8_t *path, size_t n) {
    if (!n) return blood_err(ERROR_INVALID_NAME);
    wchar_t name[128];
    if (path[0] == '\\') {
        wchar_t *remote = widen(path, n);
        uint32_t err = remote ? share_end(remote) : blood_err(ERROR_NOT_ENOUGH_MEMORY);
        free(remote);
        return err;
    }
    wchar_t letter = (wchar_t)(path[0] & ~32), local[] = {letter, L':', 0};
    return mount_name(letter, name, 128) ? mount_end(letter) : share_end(local);
}
