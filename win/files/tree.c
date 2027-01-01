// Walks folders on several threads at the same time. Folders and batches of files are items on one
// stack. The walk leaves a folder when the last item below it is done.
#include "tree.h"
#include <winioctl.h>
#include <stdlib.h>
#include <string.h>

#define MAX_THREADS 16
#define BATCH 32

typedef struct TreeFile { wchar_t *name; uint64_t size; DWORD attrs; } TreeFile;

typedef struct TreeItem {
    struct TreeItem *next;
    TreeDir *dir;
    size_t files; // 0 for the folder itself
    TreeFile file[];
} TreeItem;

wchar_t *path_join(const wchar_t *dir, const wchar_t *name) {
    size_t d = wcslen(dir), n = wcslen(name);
    bool slash = d && dir[d - 1] != L'\\';
    bool lengthen = d + n + 2 >= 240 && wcsncmp(dir, L"\\\\?\\", 4);
    bool unc = lengthen && dir[0] == L'\\' && dir[1] == L'\\';
    const wchar_t *pre = !lengthen ? L"" : unc ? L"\\\\?\\UNC\\" : L"\\\\?\\";
    size_t p = wcslen(pre);
    wchar_t *out = malloc((p + d + n + 2) * sizeof *out);
    if (!out) return NULL;
    if (unc) { dir += 2; d -= 2; }
    memcpy(out, pre, p * sizeof *out);
    memcpy(out + p, dir, d * sizeof *out);
    if (slash) out[p + d++] = L'\\';
    memcpy(out + p + d, name, (n + 1) * sizeof *out);
    return out;
}

void tree_fail(Tree *t, const wchar_t *path, uint32_t code) {
    AcquireSRWLockExclusive(&t->lock);
    blob_put(&t->failures, &code, sizeof code);
    blob_put_wide(&t->failures, path);
    ReleaseSRWLockExclusive(&t->lock);
}

static bool stopped(Tree *t) { return t->job->stop && *t->job->stop; }

static bool push(Tree *t, TreeItem *item) {
    if (!item) return false;
    InterlockedIncrement(&item->dir->pending);
    AcquireSRWLockExclusive(&t->lock);
    item->next = t->top;
    t->top = item;
    t->open++;
    ReleaseSRWLockExclusive(&t->lock);
    WakeConditionVariable(&t->more);
    return true;
}

static TreeItem *pop(Tree *t) {
    AcquireSRWLockExclusive(&t->lock);
    while (!t->top && t->open) SleepConditionVariableSRW(&t->more, &t->lock, INFINITE, 0);
    TreeItem *item = t->top;
    if (item) t->top = item->next;
    ReleaseSRWLockExclusive(&t->lock);
    return item;
}

static void finish(Tree *t) {
    AcquireSRWLockExclusive(&t->lock);
    bool last = --t->open == 0;
    ReleaseSRWLockExclusive(&t->lock);
    if (last) WakeAllConditionVariable(&t->more);
}

// One item below `d` is done. After the last item, the walk leaves the folder, then its parent, and so on.
static void settle(Tree *t, TreeDir *d) {
    while (d && InterlockedDecrement(&d->pending) == 0) {
        if (t->job->leave && !stopped(t)) {
            uint32_t err = t->job->leave(t, d);
            if (err) {
                InterlockedExchange(&d->failed, 1);
                tree_fail(t, d->src, err);
            }
        }
        TreeDir *up = d->parent;
        if (up && d->failed) InterlockedExchange(&up->failed, 1);
        free(d->src);
        free(d->dst);
        free(d);
        d = up;
    }
}

static TreeItem *dir_item(TreeDir *parent, const wchar_t *src, const wchar_t *dst, const wchar_t *name) {
    TreeDir *d = calloc(1, sizeof *d);
    TreeItem *item = calloc(1, sizeof *item);
    if (d && item) {
        d->parent = parent;
        d->src = name ? path_join(src, name) : _wcsdup(src);
        d->dst = !dst ? NULL : name ? path_join(dst, name) : _wcsdup(dst);
        item->dir = d;
        if (d->src && (!dst || d->dst)) return item;
        free(d->src);
        free(d->dst);
    }
    free(d);
    free(item);
    return NULL;
}

static void flush_files(Tree *t, TreeItem **batch) {
    if (*batch && (*batch)->files) push(t, *batch);
    else free(*batch);
    *batch = NULL;
}

static void add_file(Tree *t, TreeDir *d, TreeItem **batch, const WIN32_FIND_DATAW *fd) {
    if (!*batch) {
        *batch = calloc(1, sizeof(TreeItem) + BATCH * sizeof(TreeFile));
        if (!*batch) { tree_fail(t, d->src, blood_err(ERROR_NOT_ENOUGH_MEMORY)); return; }
        (*batch)->dir = d;
    }
    TreeFile *f = &(*batch)->file[(*batch)->files++];
    f->name = _wcsdup(fd->cFileName);
    f->size = ((uint64_t)fd->nFileSizeHigh << 32) | fd->nFileSizeLow;
    f->attrs = fd->dwFileAttributes;
    if ((*batch)->files == BATCH) flush_files(t, batch);
}

static void read_folder(Tree *t, TreeDir *d) {
    uint32_t err = t->job->enter ? t->job->enter(t, d) : 0;
    HANDLE h = INVALID_HANDLE_VALUE;
    WIN32_FIND_DATAW fd;
    if (!err) {
        wchar_t *all = path_join(d->src, L"*");
        h = all ? FindFirstFileExW(all, FindExInfoBasic, &fd, FindExSearchNameMatch, NULL, FIND_FIRST_EX_LARGE_FETCH) : INVALID_HANDLE_VALUE;
        if (h == INVALID_HANDLE_VALUE && GetLastError() != ERROR_FILE_NOT_FOUND) err = blood_err(GetLastError());
        free(all);
    }
    if (err) {
        InterlockedExchange(&d->failed, 1);
        tree_fail(t, d->src, err);
    }
    if (h == INVALID_HANDLE_VALUE) return;
    TreeItem *batch = NULL;
    do {
        if (fd.cFileName[0] == L'.' && (!fd.cFileName[1] || (fd.cFileName[1] == L'.' && !fd.cFileName[2]))) continue;
        // A link is a file here, so the walk never goes out of the tree.
        bool walk = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && !(fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT);
        if (!walk) add_file(t, d, &batch, &fd);
        else {
            TreeItem *item = dir_item(d, d->src, d->dst, fd.cFileName);
            // The folder counts as an item of its parent until the walk leaves it.
            if (item) {
                InterlockedIncrement(&d->pending);
                push(t, item);
            } else tree_fail(t, d->src, blood_err(ERROR_NOT_ENOUGH_MEMORY));
        }
    } while (!stopped(t) && FindNextFileW(h, &fd));
    FindClose(h);
    flush_files(t, &batch);
}

static void work_files(Tree *t, TreeItem *item) {
    for (size_t i = 0; i < item->files; i++) {
        TreeFile *f = &item->file[i];
        if (f->name && t->job->file && !stopped(t)) {
            uint32_t err = t->job->file(t, item->dir, f->name, f->size, f->attrs);
            if (err) {
                InterlockedExchange(&item->dir->failed, 1);
                wchar_t *p = path_join(item->dir->src, f->name);
                if (p) tree_fail(t, p, err);
                free(p);
            }
        }
        free(f->name);
    }
}

static DWORD WINAPI work(LPVOID arg) {
    Tree *t = arg;
    for (TreeItem *item; (item = pop(t));) {
        TreeDir *d = item->dir;
        if (item->files) work_files(t, item);
        else if (!stopped(t)) read_folder(t, d);
        settle(t, d);
        free(item);
        finish(t);
    }
    return 0;
}

void tree_walk(Tree *t, const wchar_t *src, const wchar_t *dst, unsigned threads) {
    InitializeSRWLock(&t->lock);
    InitializeConditionVariable(&t->more);
    TreeItem *root = dir_item(NULL, src, dst, NULL);
    if (!root) { tree_fail(t, src, blood_err(ERROR_NOT_ENOUGH_MEMORY)); return; }
    push(t, root);
    HANDLE all[MAX_THREADS];
    unsigned n = 0;
    while (n + 1 < threads && n < MAX_THREADS && (all[n] = CreateThread(NULL, 0, work, t, 0, NULL))) n++;
    work(t);
    if (n) WaitForMultipleObjects(n, all, TRUE, INFINITE);
    for (unsigned i = 0; i < n; i++) CloseHandle(all[i]);
}

// A hard disk becomes slower with each added thread. A solid state drive becomes faster.
unsigned tree_threads(const wchar_t *path) {
    if (drive_is_remote(path)) return 4;
    if (!wcsncmp(path, L"\\\\?\\", 4)) path += 4;
    wchar_t volume[] = {L'\\', L'\\', L'.', L'\\', path[0], L':', 0};
    HANDLE h = CreateFileW(volume, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    DEVICE_SEEK_PENALTY_DESCRIPTOR seek = {0};
    STORAGE_PROPERTY_QUERY ask = {.PropertyId = StorageDeviceSeekPenaltyProperty, .QueryType = PropertyStandardQuery};
    DWORD got = 0;
    bool slow = h != INVALID_HANDLE_VALUE && DeviceIoControl(h, IOCTL_STORAGE_QUERY_PROPERTY, &ask, sizeof ask, &seek, sizeof seek, &got, NULL) && seek.IncursSeekPenalty;
    if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
    if (slow) return 2;
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    return si.dwNumberOfProcessors < 4 ? 4 : si.dwNumberOfProcessors > MAX_THREADS ? MAX_THREADS : si.dwNumberOfProcessors;
}

static uint32_t add_size(Tree *t, TreeDir *d, const wchar_t *name, uint64_t size, DWORD attrs) {
    (void)d; (void)name;
    if (!(attrs & FILE_ATTRIBUTE_REPARSE_POINT)) InterlockedAdd64(t->ctx, (LONG64)size);
    return 0;
}

// The total bytes of the files below `path`, or of the file itself. Links count as zero.
uint64_t tree_size(const wchar_t *path, volatile LONG *stop) {
    WIN32_FILE_ATTRIBUTE_DATA a;
    if (!GetFileAttributesExW(path, GetFileExInfoStandard, &a)) return 0;
    if (a.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) return 0;
    if (!(a.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) return ((uint64_t)a.nFileSizeHigh << 32) | a.nFileSizeLow;
    volatile LONG64 total = 0;
    TreeJob job = {.file = add_size, .stop = stop};
    Tree t = {.job = &job, .ctx = (void *)&total};
    tree_walk(&t, path, NULL, tree_threads(path) / 2 + 1);
    free(t.failures.data);
    return (uint64_t)total;
}
