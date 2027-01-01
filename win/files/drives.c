// The drives, with their labels and free space. Asking a network drive that is asleep or gone can
// take a minute, so every drive is asked on a thread of its own and nobody waits for a slow one:
// it is listed by its letter, and `WATCH_DRIVES` tells the window when it has answered.
#include "../core/vein_win.h"
#include <stdio.h>

#define DRIVES 26
#define PATIENCE_MS 250

typedef struct Drive {
    volatile LONG busy;
    HANDLE answered;
    uint64_t total, free;
    wchar_t label[MAX_PATH + 1];
} Drive;

static Drive g_drives[DRIVES];
static SRWLOCK g_drives_lock = SRWLOCK_INIT;

static DWORD WINAPI ask_drive(LPVOID arg) {
    Drive *d = arg;
    wchar_t root[] = {(wchar_t)(L'A' + (d - g_drives)), L':', L'\\', 0};
    ULONGLONG began = GetTickCount64();
    ULARGE_INTEGER avail = {0}, total = {0};
    wchar_t label[MAX_PATH + 1] = {0};
    SetThreadErrorMode(SEM_FAILCRITICALERRORS, NULL);
    if (GetDiskFreeSpaceExW(root, &avail, &total, NULL))
        GetVolumeInformationW(root, label, MAX_PATH + 1, NULL, NULL, NULL, NULL, 0);
    AcquireSRWLockExclusive(&g_drives_lock);
    bool news = d->total != total.QuadPart || wcscmp(d->label, label);
    d->total = total.QuadPart;
    d->free = avail.QuadPart;
    wcscpy_s(d->label, MAX_PATH + 1, label);
    ReleaseSRWLockExclusive(&g_drives_lock);
    InterlockedExchange(&d->busy, 0);
    SetEvent(d->answered);
    // Whoever asked has given up by now.
    if (news && GetTickCount64() - began >= PATIENCE_MS) watch_hit(WATCH_DRIVES);
    return 0;
}

static void ask_again(Drive *d) {
    if (!d->answered) d->answered = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!d->answered || InterlockedExchange(&d->busy, 1)) return;
    ResetEvent(d->answered);
    HANDLE t = CreateThread(NULL, 0, ask_drive, d, 0, NULL);
    if (t) CloseHandle(t);
    else InterlockedExchange(&d->busy, 0);
}

// Whether the drive answers now. One that sleeps can call itself a fixed disk all the same, and
// whoever reads from it waits with it.
bool drive_answers(wchar_t letter) {
    Drive *d = &g_drives[(letter | 32) - L'a'];
    ask_again(d);
    return d->answered && WaitForSingleObject(d->answered, PATIENCE_MS) == WAIT_OBJECT_0;
}

static void put_drive(Blob *b, int i) {
    char path[] = {(char)('A' + i), ':', '\\', 0};
    AcquireSRWLockShared(&g_drives_lock);
    blob_put(b, &g_drives[i].total, 8);
    blob_put(b, &g_drives[i].free, 8);
    blob_put(b, path, sizeof path);
    blob_put_wide(b, g_drives[i].label);
    ReleaseSRWLockShared(&g_drives_lock);
}

bool drive_is_remote(const wchar_t *path) {
    if (!wcsncmp(path, L"\\\\?\\", 4)) path += 4;
    if (path[0] == L'\\' || !wcsncmp(path, L"UNC\\", 4)) return true;
    wchar_t root[] = {path[0], L':', L'\\', 0};
    return path[0] && path[1] == L':' && GetDriveTypeW(root) == DRIVE_REMOTE;
}

// Whether `path` is on a drive of this computer that answered last time and is not being asked.
bool drive_awake(const wchar_t *path) {
    if (drive_is_remote(path)) return false;
    if (!wcsncmp(path, L"\\\\?\\", 4)) path += 4;
    unsigned i = (path[0] | 32) - L'a';
    return i < DRIVES && g_drives[i].answered && !g_drives[i].busy && g_drives[i].total;
}

// Records: u64 total, u64 free, path NUL, label NUL. An empty card reader is left out. A drive that
// has not answered yet has a total of 0.
uint64_t vein_drives(void) {
    Blob *b = blob_new();
    if (!b) return 0;
    DWORD mask = GetLogicalDrives();
    for (int i = 0; i < DRIVES; i++) if (mask >> i & 1) ask_again(&g_drives[i]);
    ULONGLONG end = GetTickCount64() + PATIENCE_MS;
    for (int i = 0; i < DRIVES; i++) {
        if (!(mask >> i & 1)) continue;
        ULONGLONG now = GetTickCount64();
        bool here = g_drives[i].answered && WaitForSingleObject(g_drives[i].answered, now < end ? (DWORD)(end - now) : 0) == WAIT_OBJECT_0;
        wchar_t root[] = {(wchar_t)(L'A' + i), L':', L'\\', 0};
        if (here && !g_drives[i].total && GetDriveTypeW(root) != DRIVE_REMOTE) continue;
        put_drive(b, i);
    }
    return (uint64_t)(uintptr_t)b;
}
