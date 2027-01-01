// The names of all the items on the drives of this computer, in memory, for a fast search. The
// first search of the full computer makes the index. A search can use the index when it still
// grows. The code deletes the index after a time without searches.
#include "tree.h"
#include <stdlib.h>
#include <string.h>

#define MAX_ITEMS (16u << 20)
#define MAX_NAMES ((size_t)512 << 20) // characters
#define NO_PARENT UINT32_MAX
#define MAX_DEPTH 512
#define LONG_PATH 32768

#define OLD_AFTER_MS (10 * 60 * 1000)
#define STALLED_MS 5000 // the code does not wait for a drive that is silent for this time

enum { IS_DIR = 1, IS_HIDDEN = 2, IS_LINK = 4, IS_ROOT = 8 }; // the first three are the same as in `put_entry`

typedef struct Item {
    uint64_t size;
    int64_t ns;
    uint32_t parent;
    uint32_t name; // the position of its first character in `names`
    uint16_t len;
    uint8_t flags;
} Item;

// Items and names never move, so a search uses no lock. It looks at the first `count` items.
typedef struct Index {
    volatile LONG refs, walks, stop, count;
    volatile LONG64 last_news;
    ULONGLONG born;
    SRWLOCK lock; // a thread that adds items takes it
    Item *items;
    wchar_t *names;
    size_t used, items_ready, names_ready; // `ready` is the number of elements that have memory
} Index;

// The folders of one drive that the code must still read.
typedef struct Walk {
    Index *ix;
    SRWLOCK lock;
    CONDITION_VARIABLE more;
    uint32_t *todo;
    size_t n, cap, open;
    volatile LONG threads;
} Walk;

static Index *g_index;
static SRWLOCK g_index_lock = SRWLOCK_INIT;

static void index_drop(Index *ix) {
    if (!ix || InterlockedDecrement(&ix->refs)) return;
    if (ix->items) VirtualFree(ix->items, 0, MEM_RELEASE);
    if (ix->names) VirtualFree(ix->names, 0, MEM_RELEASE);
    free(ix);
}

// ---------------------------------------------------------------- how to fill the index

static bool grow(void *base, size_t *ready, size_t want, size_t most, size_t each) {
    const size_t step = 1 << 16;
    if (want <= *ready) return true;
    if (want > most) return false;
    size_t next = min((want + step - 1) / step * step, most);
    if (!VirtualAlloc(base, next * each, MEM_COMMIT, PAGE_READWRITE)) return false;
    *ready = next;
    return true;
}

// Adds one item. The caller must have the lock. The item becomes visible when the caller increases `count`.
static bool add_item(Index *ix, uint32_t at, Item item, const wchar_t *name) {
    if (!grow(ix->items, &ix->items_ready, (size_t)at + 1, MAX_ITEMS, sizeof(Item))) return false;
    if (!grow(ix->names, &ix->names_ready, ix->used + item.len, MAX_NAMES, sizeof(wchar_t))) return false;
    item.name = (uint32_t)ix->used;
    memcpy(ix->names + ix->used, name, item.len * sizeof(wchar_t));
    ix->used += item.len;
    ix->items[at] = item;
    return true;
}

// Writes the path of an item, without a NUL, and returns its length, or 0 when the path is too long.
static size_t item_path(const Index *ix, uint32_t id, wchar_t *out, size_t room) {
    uint32_t up[MAX_DEPTH];
    size_t depth = 0, at = 0;
    for (; id != NO_PARENT; id = ix->items[id].parent) {
        if (depth == MAX_DEPTH) return 0;
        up[depth++] = id;
    }
    for (size_t i = depth; i--;) {
        const Item *it = &ix->items[up[i]];
        if (at + it->len + 2 > room) return 0;
        if (at) out[at++] = L'\\';
        memcpy(out + at, ix->names + it->name, it->len * sizeof *out);
        at += it->len;
    }
    return at;
}

static void add_todo(Walk *w, uint32_t id) {
    AcquireSRWLockExclusive(&w->lock);
    if (w->n == w->cap) {
        size_t cap = w->cap ? w->cap * 2 : 1024;
        uint32_t *more = realloc(w->todo, cap * sizeof *more);
        if (!more) { ReleaseSRWLockExclusive(&w->lock); return; }
        w->todo = more;
        w->cap = cap;
    }
    w->todo[w->n++] = id;
    w->open++;
    ReleaseSRWLockExclusive(&w->lock);
    WakeConditionVariable(&w->more);
}

static bool next_todo(Walk *w, uint32_t *id) {
    AcquireSRWLockExclusive(&w->lock);
    while (!w->n && w->open) SleepConditionVariableSRW(&w->more, &w->lock, INFINITE, 0);
    bool some = w->n;
    if (some) *id = w->todo[--w->n];
    ReleaseSRWLockExclusive(&w->lock);
    return some;
}

static void done_todo(Walk *w) {
    AcquireSRWLockExclusive(&w->lock);
    bool last = --w->open == 0;
    ReleaseSRWLockExclusive(&w->lock);
    if (last) WakeAllConditionVariable(&w->more);
}

static Item item_of(const WIN32_FIND_DATAW *fd, uint32_t parent, uint8_t above) {
    bool link = (fd->dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) && (fd->dwReserved0 == IO_REPARSE_TAG_SYMLINK || fd->dwReserved0 == IO_REPARSE_TAG_MOUNT_POINT);
    uint64_t ft = ((uint64_t)fd->ftLastWriteTime.dwHighDateTime << 32) | fd->ftLastWriteTime.dwLowDateTime;
    Item it = {.parent = parent, .len = (uint16_t)wcslen(fd->cFileName), .ns = ((int64_t)ft - 116444736000000000LL) * 100};
    // The contents of a hidden folder are also hidden.
    it.flags = above & IS_HIDDEN;
    if (fd->dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) it.flags |= IS_DIR;
    else it.size = ((uint64_t)fd->nFileSizeHigh << 32) | fd->nFileSizeLow;
    if (fd->dwFileAttributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)) it.flags |= IS_HIDDEN;
    if (link) it.flags |= IS_LINK;
    return it;
}

#define CHUNK 64

// Adds a group of entries at the same time, and puts their folders in the queue.
static void add_chunk(Walk *w, uint32_t parent, const WIN32_FIND_DATAW *fd, size_t n) {
    Index *ix = w->ix;
    uint8_t above = ix->items[parent].flags;
    AcquireSRWLockExclusive(&ix->lock);
    uint32_t first = (uint32_t)ix->count, at = first;
    for (size_t i = 0; i < n; i++) {
        if (!add_item(ix, at, item_of(&fd[i], parent, above), fd[i].cFileName)) break;
        at++;
    }
    InterlockedExchange(&ix->count, (LONG)at);
    ReleaseSRWLockExclusive(&ix->lock);
    InterlockedExchange64(&ix->last_news, (LONG64)GetTickCount64());
    for (uint32_t i = first; i < at; i++) if ((ix->items[i].flags & (IS_DIR | IS_LINK)) == IS_DIR) add_todo(w, i);
}

static void read_names(Walk *w, uint32_t id, wchar_t *path, WIN32_FIND_DATAW *fd) {
    wcscpy_s(path, 5, L"\\\\?\\");
    size_t len = item_path(w->ix, id, path + 4, LONG_PATH - 8);
    if (!len) return;
    wcscpy_s(path + 4 + len, 3, L"\\*");
    size_t n = 0;
    HANDLE h = FindFirstFileExW(path, FindExInfoBasic, &fd[0], FindExSearchNameMatch, NULL, FIND_FIRST_EX_LARGE_FETCH);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        const wchar_t *name = fd[n].cFileName;
        if (name[0] == L'.' && (!name[1] || (name[1] == L'.' && !name[2]))) continue;
        if (++n == CHUNK) { add_chunk(w, id, fd, n); n = 0; }
    } while (!w->ix->stop && FindNextFileW(h, &fd[n]));
    FindClose(h);
    if (n) add_chunk(w, id, fd, n);
}

static DWORD WINAPI walk_drive(LPVOID arg) {
    Walk *w = arg;
    wchar_t *path = malloc(LONG_PATH * sizeof *path);
    WIN32_FIND_DATAW *fd = malloc(CHUNK * sizeof *fd);
    SetThreadErrorMode(SEM_FAILCRITICALERRORS, NULL);
    for (uint32_t id; next_todo(w, &id);) {
        if (path && fd && !w->ix->stop) read_names(w, id, path, fd);
        done_todo(w);
    }
    free(path);
    free(fd);
    if (InterlockedDecrement(&w->threads)) return 0;
    InterlockedDecrement(&w->ix->walks);
    index_drop(w->ix);
    free(w->todo);
    free(w);
    return 0;
}

static void start_drive(Index *ix, wchar_t letter) {
    wchar_t root[] = {letter, L':', L'\\', 0};
    Walk *w = calloc(1, sizeof *w);
    if (!w) return;
    w->ix = ix;
    AcquireSRWLockExclusive(&ix->lock);
    uint32_t id = (uint32_t)ix->count;
    bool added = add_item(ix, id, (Item){.parent = NO_PARENT, .len = 2, .flags = IS_DIR | IS_ROOT}, root);
    if (added) InterlockedExchange(&ix->count, (LONG)id + 1);
    ReleaseSRWLockExclusive(&ix->lock);
    if (added) add_todo(w, id);
    unsigned threads = added ? tree_threads(root) / 2 + 1 : 0;
    InterlockedIncrement(&ix->refs);
    InterlockedIncrement(&ix->walks);
    // This thread counts as one until all the threads start.
    w->threads = 1;
    for (unsigned i = 0; i < threads; i++) {
        InterlockedIncrement(&w->threads);
        HANDLE t = CreateThread(NULL, 0, walk_drive, w, 0, NULL);
        if (t) CloseHandle(t);
        else InterlockedDecrement(&w->threads);
    }
    if (InterlockedDecrement(&w->threads)) return;
    InterlockedDecrement(&ix->walks);
    index_drop(ix);
    free(w->todo);
    free(w);
}

static Index *index_new(void) {
    Index *ix = calloc(1, sizeof *ix);
    if (!ix) return NULL;
    ix->refs = 1;
    ix->born = GetTickCount64();
    ix->last_news = (LONG64)ix->born;
    ix->items = VirtualAlloc(NULL, MAX_ITEMS * sizeof(Item), MEM_RESERVE, PAGE_READWRITE);
    ix->names = VirtualAlloc(NULL, MAX_NAMES * sizeof(wchar_t), MEM_RESERVE, PAGE_READWRITE);
    if (!ix->items || !ix->names) { index_drop(ix); return NULL; }
    DWORD mask = GetLogicalDrives();
    for (int i = 0; i < 26; i++) {
        wchar_t root[] = {(wchar_t)(L'A' + i), L':', L'\\', 0};
        if ((mask >> i & 1) && !drive_is_remote(root) && drive_answers(root[0])) start_drive(ix, root[0]);
    }
    return ix;
}

// ---------------------------------------------------------------- how to search the index

// The current index. Makes a new one if there is none or if it is old. Use `vein_index_close` to release it.
uint64_t vein_index_open(void) {
    AcquireSRWLockExclusive(&g_index_lock);
    if (g_index && GetTickCount64() - g_index->born > OLD_AFTER_MS) {
        InterlockedExchange(&g_index->stop, 1);
        index_drop(g_index);
        g_index = NULL;
    }
    if (!g_index) g_index = index_new();
    Index *ix = g_index;
    if (ix) InterlockedIncrement(&ix->refs);
    ReleaseSRWLockExclusive(&g_index_lock);
    return (uint64_t)(uintptr_t)ix;
}

void vein_index_close(uint64_t h) { index_drop((Index *)(uintptr_t)h); }

// Releases the index. The next search makes a new index.
void vein_index_forget(void) {
    AcquireSRWLockExclusive(&g_index_lock);
    if (g_index) InterlockedExchange(&g_index->stop, 1);
    index_drop(g_index);
    g_index = NULL;
    ReleaseSRWLockExclusive(&g_index_lock);
}

// True if the walks still add names.
uint32_t vein_index_growing(uint64_t h) {
    Index *ix = (Index *)(uintptr_t)h;
    return ix->walks && !ix->stop && GetTickCount64() - (ULONGLONG)ix->last_news < STALLED_MS;
}

static wchar_t g_upper[65536];

static BOOL CALLBACK fill_upper(PINIT_ONCE once, PVOID arg, PVOID *out) {
    (void)once; (void)arg; (void)out;
    for (int i = 0; i < 65536; i++) g_upper[i] = (wchar_t)i;
    CharUpperBuffW(g_upper + 1, 65535);
    return TRUE;
}

static bool holds(const wchar_t *name, size_t len, const wchar_t *want, size_t n) {
    for (size_t i = 0; i + n <= len; i++) {
        size_t k = 0;
        while (k < n && g_upper[name[i + k]] == want[k]) k++;
        if (k == n) return true;
    }
    return false;
}

static bool put_found(Blob *b, const Index *ix, uint32_t id, wchar_t *path) {
    size_t len = item_path(ix, id, path, LONG_PATH - 1);
    if (!len) return false;
    path[len] = 0;
    // The window cannot show a name that is not valid UTF-16.
    if (!WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, path, -1, NULL, 0, NULL, NULL)) return false;
    const Item *it = &ix->items[id];
    uint8_t flags = it->flags & (IS_DIR | IS_HIDDEN | IS_LINK);
    blob_put(b, &flags, 1);
    blob_put(b, &it->size, 8);
    blob_put(b, &it->ns, 8);
    blob_put_wide(b, path);
    return true;
}

// Records of the items that have `needle` in their name, from item `*at`, with a maximum of `most` per
// call. Each record is u8 flags as in a listing, u64 size, i64 unix ns, path NUL. `*at` moves to the
// first item that the search did not examine.
uint64_t vein_index_find(uint64_t h, const uint8_t *needle, size_t n, uint32_t hidden, uint32_t most, uint64_t *at) {
    static INIT_ONCE once = INIT_ONCE_STATIC_INIT;
    InitOnceExecuteOnce(&once, fill_upper, NULL, NULL);
    const Index *ix = (const Index *)(uintptr_t)h;
    Blob *b = blob_new();
    wchar_t *want = widen(needle, n), *path = malloc(LONG_PATH * sizeof *path);
    if (b && want && path) {
        size_t len = wcslen(want);
        for (size_t i = 0; i < len; i++) want[i] = g_upper[want[i]];
        uint32_t end = (uint32_t)InterlockedCompareExchange((volatile LONG *)&ix->count, 0, 0), i = (uint32_t)*at;
        for (; i < end && most; i++) {
            const Item *it = &ix->items[i];
            if ((it->flags & IS_ROOT) || (!hidden && (it->flags & IS_HIDDEN))) continue;
            if (holds(ix->names + it->name, it->len, want, len) && put_found(b, ix, i, path)) most--;
        }
        *at = i;
    }
    free(want);
    free(path);
    return (uint64_t)(uintptr_t)b;
}
