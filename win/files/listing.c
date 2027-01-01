// Listing a folder, asking what a path is, and the user's own folders.
#include "../core/vein_win.h"
#include <ole2.h>
#include <shlobj.h>
#include <stdlib.h>
#include <string.h>

// Whoever asks a drive that sleeps or is gone waits with it, for a minute or for ever, and such a drive
// may call itself a local disk. So they are asked on a thread of their own, which is left behind
// when it takes too long.
#define LIST_PATIENCE_MS 10000
#define KIND_PATIENCE_MS 1500 // the window itself waits for these

typedef struct Errand {
    volatile LONG refs;
    HANDLE done;
    ULONGLONG began;
    wchar_t *path;
    void (*run)(struct Errand *);
    Blob *blob;
    uint32_t out;
} Errand;

static void errand_drop(Errand *e) {
    if (InterlockedDecrement(&e->refs)) return;
    if (e->done) CloseHandle(e->done);
    blob_drop(e->blob);
    free(e->path);
    free(e);
}

static DWORD WINAPI errand_main(LPVOID arg) {
    Errand *e = arg;
    e->run(e);
    SetEvent(e->done);
    errand_drop(e);
    return 0;
}

// Starts `run` for `path`, which it takes over.
static Errand *errand_start(wchar_t *path, void (*run)(Errand *)) {
    Errand *e = calloc(1, sizeof *e);
    if (!e) { free(path); return NULL; }
    *e = (Errand){.refs = 2, .done = CreateEventW(NULL, TRUE, FALSE, NULL), .began = GetTickCount64(), .path = path, .run = run};
    HANDLE t = e->done ? CreateThread(NULL, 0, errand_main, e, 0, NULL) : NULL;
    if (t) { CloseHandle(t); return e; }
    errand_drop(e);
    errand_drop(e);
    return NULL;
}

static bool errand_done(const Errand *e, DWORD ms) { return WaitForSingleObject(e->done, ms) == WAIT_OBJECT_0; }

static bool is_link(const WIN32_FIND_DATAW *fd) {
    return (fd->dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) &&
           (fd->dwReserved0 == IO_REPARSE_TAG_SYMLINK || fd->dwReserved0 == IO_REPARSE_TAG_MOUNT_POINT);
}

// One record: u8 flags (1 dir, 2 hidden, 4 link), u64 size, i64 unix ns, u32 name length, name.
static void put_entry(Blob *b, const WIN32_FIND_DATAW *fd) {
    if (!wcscmp(fd->cFileName, L".") || !wcscmp(fd->cFileName, L"..")) return;
    char name[MAX_PATH * 4];
    int nn = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, fd->cFileName, -1, name, sizeof name, NULL, NULL);
    if (nn <= 1) return; // unpaired surrogates cannot be represented, so the item is left alone
    uint8_t flags = 0;
    if (fd->dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) flags |= 1;
    if (fd->dwFileAttributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)) flags |= 2;
    if (is_link(fd)) flags |= 4;
    uint64_t size = ((uint64_t)fd->nFileSizeHigh << 32) | fd->nFileSizeLow;
    uint64_t ft = ((uint64_t)fd->ftLastWriteTime.dwHighDateTime << 32) | fd->ftLastWriteTime.dwLowDateTime;
    int64_t ns = ((int64_t)ft - 116444736000000000LL) * 100;
    uint32_t name_len = (uint32_t)(nn - 1);
    blob_put(b, &flags, 1);
    blob_put(b, &size, 8);
    blob_put(b, &ns, 8);
    blob_put(b, &name_len, 4);
    blob_put(b, name, name_len);
}

static void list_dir(Errand *e) {
    size_t len = wcslen(e->path), cap = len + 3;
    wchar_t *pat = calloc(cap, sizeof(wchar_t));
    Blob *b = blob_new();
    if (!pat || !b) { free(pat); blob_drop(b); e->out = blood_err(ERROR_OUTOFMEMORY); return; }
    wcscpy_s(pat, cap, e->path);
    if (len && pat[len - 1] != L'\\') wcscat_s(pat, cap, L"\\");
    wcscat_s(pat, cap, L"*");
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileExW(pat, FindExInfoBasic, &fd, FindExSearchNameMatch, NULL, FIND_FIRST_EX_LARGE_FETCH);
    free(pat);
    if (h != INVALID_HANDLE_VALUE) {
        do put_entry(b, &fd);
        while (FindNextFileW(h, &fd));
        FindClose(h);
        e->blob = b;
        return;
    }
    e->out = blood_err(GetLastError());
    // A missing final component and an empty drive root look the same to FindFirstFile; only an
    // existing directory may answer as empty.
    if (e->out == 2 && GetFileAttributesW(e->path) != INVALID_FILE_ATTRIBUTES) {
        e->out = 0;
        e->blob = b;
    } else blob_drop(b);
}

// Reading a folder in steps, so that one that does not answer holds up nobody: `begin` starts it,
// `wait` says whether there is an answer or no hope of one, and `end` gives the records of its
// entries, see `put_entry`, or an error.
uint64_t vein_list_begin(const uint8_t *path, size_t n) {
    wchar_t *dir = widen_path(path, n);
    return (uint64_t)(uintptr_t)(dir ? errand_start(dir, list_dir) : NULL);
}

uint32_t vein_list_wait(uint64_t h, uint32_t ms) {
    const Errand *e = (const Errand *)(uintptr_t)h;
    return !e || errand_done(e, ms) || GetTickCount64() - e->began >= LIST_PATIENCE_MS;
}

uint64_t vein_list_end(uint64_t h, uint32_t *err) {
    Errand *e = (Errand *)(uintptr_t)h;
    Blob *b = NULL;
    if (!e) { *err = blood_err(ERROR_INVALID_NAME); return 0; }
    if (errand_done(e, 0)) {
        *err = e->out;
        b = e->blob;
        e->blob = NULL;
    } else *err = blood_err(ERROR_SEM_TIMEOUT);
    errand_drop(e);
    return (uint64_t)(uintptr_t)b;
}

// All of it at once, for those who have nothing else to do.
uint64_t vein_list(const uint8_t *path, size_t n, uint32_t *err) {
    uint64_t h = vein_list_begin(path, n);
    if (h) vein_list_wait(h, LIST_PATIENCE_MS);
    return vein_list_end(h, err);
}

static void find_kind(Errand *e) {
    WIN32_FIND_DATAW fd;
    DWORD a = GetFileAttributesW(e->path);
    if (a == INVALID_FILE_ATTRIBUTES) return;
    e->out = 1 | ((a & FILE_ATTRIBUTE_DIRECTORY) ? 2 : 0);
    if (!(a & FILE_ATTRIBUTE_REPARSE_POINT)) return;
    HANDLE h = FindFirstFileW(e->path, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    if (is_link(&fd)) e->out |= 4;
    FindClose(h);
}

// 0 missing, otherwise 1 | 2 dir | 4 link.
uint32_t vein_kind(const uint8_t *path, size_t n) {
    wchar_t *w = widen_path(path, n);
    uint32_t kind = 0;
    if (!w) return 0;
    if (drive_awake(w)) {
        Errand here = {.path = w, .run = find_kind};
        find_kind(&here);
        free(w);
        return here.out;
    }
    Errand *e = errand_start(w, find_kind);
    if (!e) return 0;
    if (errand_done(e, KIND_PATIENCE_MS)) kind = e->out;
    errand_drop(e);
    return kind;
}

// name NUL path NUL, for each known folder that exists.
uint64_t vein_places(void) {
    static const struct { const wchar_t *name; const KNOWNFOLDERID *id; } P[] = {
        {L"Home", &FOLDERID_Profile},       {L"Desktop", &FOLDERID_Desktop}, {L"Downloads", &FOLDERID_Downloads},
        {L"Documents", &FOLDERID_Documents}, {L"Pictures", &FOLDERID_Pictures}, {L"Music", &FOLDERID_Music},
        {L"Videos", &FOLDERID_Videos},
    };
    Blob *b = blob_new();
    if (!b) return 0;
    for (size_t i = 0; i < sizeof P / sizeof P[0]; i++) {
        PWSTR w = NULL;
        if (SUCCEEDED(SHGetKnownFolderPath(P[i].id, 0, NULL, &w)) && w) {
            blob_put_wide(b, P[i].name);
            blob_put_wide(b, w);
        }
        CoTaskMemFree(w);
    }
    return (uint64_t)(uintptr_t)b;
}

// The working directory as a blob (path plus its NUL), empty on failure.
uint64_t vein_cwd(void) {
    wchar_t buf[MAX_PATH];
    Blob *b = blob_new();
    if (b && GetCurrentDirectoryW(MAX_PATH, buf)) blob_put_wide(b, buf);
    return (uint64_t)(uintptr_t)b;
}

