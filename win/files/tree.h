// Walks folders on several threads at the same time.
#pragma once
#include "../core/vein_win.h"

typedef struct TreeDir {
    struct TreeDir *parent;
    volatile LONG pending; // the folder itself during its read, and all the items below it that are not done
    volatile LONG failed;  // an item below it failed
    wchar_t *src, *dst;
} TreeDir;

typedef struct Tree Tree;

// The functions of a walk. All of them operate on worker threads. The walk ignores callbacks that are not set.
typedef struct TreeJob {
    uint32_t (*enter)(Tree *t, TreeDir *d);                                         // before its contents
    uint32_t (*file)(Tree *t, TreeDir *d, const wchar_t *name, uint64_t size, DWORD attrs); // all items that the walk does not go into
    uint32_t (*leave)(Tree *t, TreeDir *d);                                         // after its contents
    volatile LONG *stop;                                                                    // a value other than zero stops the walk
} TreeJob;

struct Tree {
    const TreeJob *job;
    void *ctx;
    // private to tree.c
    SRWLOCK lock;
    CONDITION_VARIABLE more;
    struct TreeItem *top;
    size_t open; // items that wait or are in work
    Blob failures;
};

// Walks `src` with `threads` threads and waits for the end. `dst` can be NULL. If it is not, each
// folder also gets the related path below `dst`. Failures are records of a u32 code and a path NUL.
void tree_walk(Tree *t, const wchar_t *src, const wchar_t *dst, unsigned threads);
void tree_fail(Tree *t, const wchar_t *path, uint32_t code);
wchar_t *path_join(const wchar_t *dir, const wchar_t *name); // can make paths longer than 260 characters
unsigned tree_threads(const wchar_t *path);                  // the best number for the drive of `path`
uint64_t tree_size(const wchar_t *path, volatile LONG *stop);
