// Lists a folder, tells what a path is, and gives the user's own folders.
#include "../core/vein_win.h"
#include <ole2.h>
#include <shlobj.h>
#include <stdlib.h>
#include <string.h>

// A request to a drive that sleeps or is gone can wait for a minute or forever. Such a drive can also tell
// Windows that it is a local disk. Thus, each request has its own thread, and the code stops its wait when
// the thread takes too long.
#define LIST_PATIENCE_MS 10000
#define KIND_PATIENCE_MS 1500 // the window itself waits for these

typedef struct Errand {
    volatile LONG refs;
    HANDLE done;
    ULONGLONG began;
    wchar_t *path;
    char *list; // paths with a NUL after each one, for an errand with more than one path
    size_t list_len;
    void (*run)(struct Errand *);
    Blob *blob;
    uint32_t out;
} Errand;

static void errand_drop(Errand *e) {
    if (InterlockedDecrement(&e->refs)) return;
    if (e->done) CloseHandle(e->done);
    blob_drop(e->blob);
    free(e->path);
    free(e->list);
    free(e);
}

static DWORD WINAPI errand_main(LPVOID arg) {
    Errand *e = arg;
    e->run(e);
    SetEvent(e->done);
    errand_drop(e);
    return 0;
}

// Starts the errand that `like` describes. The errand then owns the path and the list of `like`.
static Errand *errand_start(Errand like) {
    Errand *e = calloc(1, sizeof *e);
    if (!e) { free(like.path); free(like.list); return NULL; }
    *e = like;
    e->refs = 2;
    e->done = CreateEventW(NULL, TRUE, FALSE, NULL);
    e->began = GetTickCount64();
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
static void put_record(Blob *b, const WIN32_FIND_DATAW *fd, const char *name, uint32_t name_len) {
    uint8_t flags = 0;
    if (fd->dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) flags |= 1;
    if (fd->dwFileAttributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)) flags |= 2;
    if (is_link(fd)) flags |= 4;
    uint64_t size = ((uint64_t)fd->nFileSizeHigh << 32) | fd->nFileSizeLow;
    uint64_t ft = ((uint64_t)fd->ftLastWriteTime.dwHighDateTime << 32) | fd->ftLastWriteTime.dwLowDateTime;
    int64_t ns = ((int64_t)ft - 116444736000000000LL) * 100;
    blob_put(b, &flags, 1);
    blob_put(b, &size, 8);
    blob_put(b, &ns, 8);
    blob_put(b, &name_len, 4);
    blob_put(b, name, name_len);
}

static void put_entry(Blob *b, const WIN32_FIND_DATAW *fd) {
    if (!wcscmp(fd->cFileName, L".") || !wcscmp(fd->cFileName, L"..")) return;
    char name[MAX_PATH * 4];
    int nn = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, fd->cFileName, -1, name, sizeof name, NULL, NULL);
    // UTF-8 cannot contain unpaired surrogates, so the code ignores the item.
    if (nn > 1) put_record(b, fd, name, (uint32_t)(nn - 1));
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
    // FindFirstFile gives the same error for a path that does not exist and for an empty drive
    // root. Only an existing directory can have an empty list as its answer.
    if (e->out == 2 && GetFileAttributesW(e->path) != INVALID_FILE_ATTRIBUTES) {
        e->out = 0;
        e->blob = b;
    } else blob_drop(b);
}

// Reads a folder in steps, so that a folder that does not answer blocks no other code. `begin` starts
// the read. `wait` tells if there is an answer, or if the time limit is past. `end` gives the records
// of the entries (see `put_entry`), or an error.
uint64_t vein_list_begin(const uint8_t *path, size_t n) {
    wchar_t *dir = widen_path(path, n);
    return (uint64_t)(uintptr_t)(dir ? errand_start((Errand){.path = dir, .run = list_dir}) : NULL);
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

// True if the drive of a path answers. `dead` records a drive that does not answer, so that the code asks it only one time.
static bool reachable(const char *path, uint32_t *dead) {
    unsigned i = (unsigned)(path[0] | 32) - 'a';
    if (i >= 26 || path[1] != ':') return true;
    if (*dead >> i & 1) return false;
    if (drive_answers((wchar_t)path[0])) return true;
    *dead |= 1u << i;
    return false;
}

// The records of files from their full paths, in sequence, without the files that are gone.
static void list_paths(Errand *e) {
    Blob *b = blob_new();
    uint32_t dead = 0;
    for (const char *p = e->list; b && p < e->list + e->list_len; p += strlen(p) + 1) {
        WIN32_FIND_DATAW fd;
        wchar_t *w = reachable(p, &dead) ? widen_path((const uint8_t *)p, strlen(p)) : NULL;
        HANDLE h = w ? FindFirstFileW(w, &fd) : INVALID_HANDLE_VALUE;
        free(w);
        if (h == INVALID_HANDLE_VALUE) continue;
        FindClose(h);
        put_record(b, &fd, p, (uint32_t)strlen(p));
    }
    e->blob = b;
}

// The same for files from different folders, as a path list. Then use `wait` and `end`.
uint64_t vein_list_these(const uint8_t *list, size_t n) {
    char *copy = calloc(n + 1, 1);
    if (!copy) return 0;
    memcpy(copy, list, n);
    return (uint64_t)(uintptr_t)errand_start((Errand){.list = copy, .list_len = n, .run = list_paths});
}

// All the steps in one call, for callers that have no other work.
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

// 0 if missing. If not, 1 | 2 dir | 4 link.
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
    Errand *e = errand_start((Errand){.path = w, .run = find_kind});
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

// The current directory as a blob (the path and its NUL), which is empty on failure.
uint64_t vein_cwd(void) {
    wchar_t buf[MAX_PATH];
    Blob *b = blob_new();
    if (b && GetCurrentDirectoryW(MAX_PATH, buf)) blob_put_wide(b, buf);
    return (uint64_t)(uintptr_t)b;
}

