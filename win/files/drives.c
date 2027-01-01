// The drives, with their labels and free space. Asking a network drive that is asleep or gone can
// take a minute, so every drive is asked on a thread of its own and nobody waits for a slow one:
// it is listed by its letter, and `WATCH_DRIVES` tells the window when it has answered.
#include "../core/vein_win.h"
#include <stdio.h>
#include <winioctl.h>
#include <winnetwk.h>

#define DRIVES 26
#define PATIENCE_MS 250

typedef struct Drive {
    volatile LONG busy;
    HANDLE answered;
    uint64_t total, free, kind;
    wchar_t label[MAX_PATH + 1];
} Drive;

static Drive g_drives[DRIVES];
static SRWLOCK g_drives_lock = SRWLOCK_INIT;

// Whether a program makes the drive up, as those of cloud services and of servers do. They call
// themselves fixed disks, but are not called like one inside Windows.
static bool made_up(const wchar_t *local) {
    wchar_t device[MAX_PATH] = {0};
    QueryDosDeviceW(local, device, MAX_PATH);
    return !wcsncmp(device, L"\\Device\\Volume{", 15);
}

// Whether a fixed disk is plugged in from outside, by the way it is attached.
static bool plugged_in(wchar_t letter) {
    wchar_t device[] = {L'\\', L'\\', L'.', L'\\', letter, L':', 0};
    HANDLE h = CreateFileW(device, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) return false;
    STORAGE_PROPERTY_QUERY query = {.PropertyId = StorageDeviceProperty, .QueryType = PropertyStandardQuery};
    STORAGE_DEVICE_DESCRIPTOR disk = {0};
    DWORD got;
    DeviceIoControl(h, IOCTL_STORAGE_QUERY_PROPERTY, &query, sizeof query, &disk, sizeof disk, &got, NULL);
    CloseHandle(h);
    return disk.BusType == BusTypeUsb || disk.BusType == BusType1394 || disk.BusType == BusTypeSd || disk.BusType == BusTypeMmc;
}

// What can be told without asking the drive itself.
static uint32_t first_guess(const wchar_t *root) {
    switch (GetDriveTypeW(root)) {
        case DRIVE_REMOTE: return DRIVE_NETWORK;
        case DRIVE_REMOVABLE: case DRIVE_CDROM: return DRIVE_EXTERNAL;
        default: return DRIVE_INTERNAL;
    }
}

// One that was connected here or by Windows gets its name from that, as its own label is the one
// of a disk far away.
static uint32_t drive_kind(const wchar_t *root, wchar_t *label) {
    wchar_t local[] = {root[0], L':', 0}, name[MAX_PATH + 1];
    DWORD size = MAX_PATH + 1;
    if (mount_name(root[0], name, MAX_PATH + 1)) {
        wcscpy_s(label, MAX_PATH + 1, name);
        return DRIVE_NETWORK | DRIVE_CONNECTED;
    }
    uint32_t kind = first_guess(root);
    if (kind == DRIVE_NETWORK && WNetGetConnectionW(local, name, &size) == NO_ERROR) {
        wchar_t *last = wcsrchr(name, L'\\');
        wcscpy_s(label, MAX_PATH + 1, last ? last + 1 : name);
        return DRIVE_NETWORK | DRIVE_CONNECTED;
    }
    if (kind != DRIVE_INTERNAL) return kind;
    if (made_up(local)) return DRIVE_NETWORK;
    return plugged_in(root[0]) ? DRIVE_EXTERNAL : DRIVE_INTERNAL;
}

static DWORD WINAPI ask_drive(LPVOID arg) {
    Drive *d = arg;
    wchar_t root[] = {(wchar_t)(L'A' + (d - g_drives)), L':', L'\\', 0};
    ULONGLONG began = GetTickCount64();
    ULARGE_INTEGER avail = {0}, total = {0};
    wchar_t label[MAX_PATH + 1] = {0};
    SetThreadErrorMode(SEM_FAILCRITICALERRORS, NULL);
    if (GetDiskFreeSpaceExW(root, &avail, &total, NULL))
        GetVolumeInformationW(root, label, MAX_PATH + 1, NULL, NULL, NULL, NULL, 0);
    uint32_t kind = drive_kind(root, label);
    AcquireSRWLockExclusive(&g_drives_lock);
    bool news = d->total != total.QuadPart || d->kind != kind || wcscmp(d->label, label);
    d->total = total.QuadPart;
    d->free = avail.QuadPart;
    d->kind = kind;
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
    wchar_t root[] = {(wchar_t)(L'A' + i), L':', L'\\', 0};
    AcquireSRWLockShared(&g_drives_lock);
    uint64_t kind = g_drives[i].total ? g_drives[i].kind : first_guess(root);
    if (GetDriveTypeW(root) != DRIVE_FIXED) kind |= DRIVE_NO_BIN;
    blob_put(b, &g_drives[i].total, 8);
    blob_put(b, &g_drives[i].free, 8);
    blob_put(b, &kind, 8);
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

// Records: u64 total, u64 free, u64 kind, path NUL, label NUL. An empty card reader is left out. A drive that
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
    share_list(b);
    return (uint64_t)(uintptr_t)b;
}
