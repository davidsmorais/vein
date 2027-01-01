// Copying, several files at a time. Nothing here ever writes over a file.
#include "tree.h"
#include <stdlib.h>
#include <string.h>

#define SMALL (1024 * 1024)
#define LARGE (64ull * 1024 * 1024)
#define LINKED_FOLDER 9002u // ERR_LINK in errors.blood

static volatile LONG64 g_done;
static volatile LONG g_cancel;
static volatile LONG64 g_last_wake;

// Two large files at once only take turns at the same disk.
static SRWLOCK g_large = SRWLOCK_INIT;

void vein_progress_reset(void) {
    InterlockedExchange64(&g_done, 0);
    InterlockedExchange(&g_cancel, 0);
}
uint64_t vein_progress_done(void) { return (uint64_t)InterlockedCompareExchange64(&g_done, 0, 0); }
void vein_cancel(void) { InterlockedExchange(&g_cancel, 1); }
uint32_t vein_cancelled(void) { return (uint32_t)InterlockedCompareExchange(&g_cancel, 0, 0); }
volatile LONG *cancel_flag(void) { return &g_cancel; }

static void add_done(uint64_t bytes) {
    InterlockedAdd64(&g_done, (LONG64)bytes);
    LONG64 now = (LONG64)GetTickCount64(), last = g_last_wake;
    if (now - last > 80 && InterlockedCompareExchange64(&g_last_wake, now, last) == last) vein_wake();
}

static DWORD CALLBACK on_progress(LARGE_INTEGER total, LARGE_INTEGER moved, LARGE_INTEGER ss, LARGE_INTEGER sm,
                                  DWORD stream, DWORD reason, HANDLE src, HANDLE dst, LPVOID ctx) {
    (void)total; (void)ss; (void)sm; (void)stream; (void)reason; (void)src; (void)dst;
    uint64_t *seen = ctx, now = (uint64_t)moved.QuadPart;
    if (now > *seen) {
        add_done(now - *seen);
        *seen = now;
    }
    return g_cancel ? PROGRESS_CANCEL : PROGRESS_CONTINUE;
}

// A cancelled or failed copy leaves no partial file behind.
static uint32_t copy_one(const wchar_t *from, const wchar_t *to, uint64_t size) {
    DWORD flags = COPY_FILE_FAIL_IF_EXISTS | COPY_FILE_COPY_SYMLINK;
    if (size <= SMALL) {
        if (!CopyFileExW(from, to, NULL, NULL, NULL, flags)) return blood_err(GetLastError());
        add_done(size);
        return 0;
    }
    uint64_t seen = 0;
    if (size >= LARGE) AcquireSRWLockExclusive(&g_large);
    BOOL ok = CopyFileExW(from, to, on_progress, &seen, NULL, flags);
    uint32_t err = ok ? 0 : blood_err(GetLastError());
    if (size >= LARGE) ReleaseSRWLockExclusive(&g_large);
    return err;
}

uint32_t vein_copy_file(const uint8_t *from, size_t fn, const uint8_t *to, size_t tn) {
    wchar_t *f = widen_path(from, fn), *t = widen_path(to, tn);
    uint32_t err = f && t ? copy_one(f, t, SMALL + 1) : blood_err(ERROR_INVALID_NAME);
    free(f);
    free(t);
    return err;
}

static uint32_t make_folder(Tree *t, TreeDir *d) {
    (void)t;
    return CreateDirectoryW(d->dst, NULL) ? 0 : blood_err(GetLastError());
}

static uint32_t copy_into(Tree *t, TreeDir *d, const wchar_t *name, uint64_t size, DWORD attrs) {
    (void)t;
    if ((attrs & FILE_ATTRIBUTE_DIRECTORY) && (attrs & FILE_ATTRIBUTE_REPARSE_POINT)) return LINKED_FOLDER;
    wchar_t *from = path_join(d->src, name), *to = path_join(d->dst, name);
    uint32_t err = from && to ? copy_one(from, to, size) : blood_err(ERROR_NOT_ENOUGH_MEMORY);
    free(from);
    free(to);
    return err;
}

// Copies a folder and all below it to `to`, which must not exist. Returns a blob with one record
// for each problem: a u32 code and the path, NUL terminated. An empty blob means all is there.
uint64_t vein_copy_tree(const uint8_t *from, size_t fn, const uint8_t *to, size_t tn) {
    wchar_t *f = widen_path(from, fn), *t = widen_path(to, tn);
    Blob *out = blob_new();
    if (f && t && out) {
        static const TreeJob job = {.enter = make_folder, .file = copy_into, .stop = &g_cancel};
        Tree tree = {.job = &job};
        unsigned a = tree_threads(f), b = tree_threads(t);
        tree_walk(&tree, f, t, a < b ? a : b);
        *out = tree.failures;
    }
    free(f);
    free(t);
    return (uint64_t)(uintptr_t)out;
}

// The files of one selection, which share no folder to walk.
typedef struct Batch {
    wchar_t **from, **to;
    uint32_t *codes;
    LONG count;
    volatile LONG next;
} Batch;

static DWORD WINAPI copy_batch(LPVOID arg) {
    Batch *b = arg;
    for (LONG i; (i = InterlockedIncrement(&b->next) - 1) < b->count;) {
        WIN32_FILE_ATTRIBUTE_DATA a = {0};
        if (g_cancel) b->codes[i] = blood_err(ERROR_REQUEST_ABORTED);
        else if (!b->from[i] || !b->to[i]) b->codes[i] = blood_err(ERROR_INVALID_NAME);
        else if (!GetFileAttributesExW(b->from[i], GetFileExInfoStandard, &a)) b->codes[i] = blood_err(GetLastError());
        else b->codes[i] = copy_one(b->from[i], b->to[i], ((uint64_t)a.nFileSizeHigh << 32) | a.nFileSizeLow);
    }
    return 0;
}

// Copies files in pairs, source and destination in turn, each followed by a NUL. Returns a blob
// with a u32 code for each pair.
uint64_t vein_copy_files(const uint8_t *pairs, size_t n) {
    Batch b = {0};
    for (size_t i = 0; i < n; i++) if (!pairs[i]) b.count++;
    b.count /= 2;
    Blob *out = blob_new();
    b.from = calloc((size_t)b.count + 1, sizeof *b.from);
    b.to = calloc((size_t)b.count + 1, sizeof *b.to);
    b.codes = calloc((size_t)b.count + 1, sizeof *b.codes);
    if (out && b.from && b.to && b.codes && b.count) {
        size_t at = 0;
        for (LONG i = 0; i < b.count * 2; i++) {
            size_t len = strnlen((const char *)pairs + at, n - at);
            (i % 2 ? b.to : b.from)[i / 2] = widen_path(pairs + at, len);
            at += len + 1;
        }
        HANDLE all[16];
        unsigned x = b.from[0] ? tree_threads(b.from[0]) : 1, y = b.to[0] ? tree_threads(b.to[0]) : 1, want = x < y ? x : y, made = 0;
        while (made + 1 < want && made + 1 < (unsigned)b.count && made < 15 && (all[made] = CreateThread(NULL, 0, copy_batch, &b, 0, NULL))) made++;
        copy_batch(&b);
        if (made) WaitForMultipleObjects(made, all, TRUE, INFINITE);
        for (unsigned i = 0; i < made; i++) CloseHandle(all[i]);
        blob_put(out, b.codes, (size_t)b.count * sizeof *b.codes);
        for (LONG i = 0; i < b.count; i++) { free(b.from[i]); free(b.to[i]); }
    }
    free(b.from);
    free(b.to);
    free(b.codes);
    return (uint64_t)(uintptr_t)out;
}
