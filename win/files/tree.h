// Walking folders on several threads at once.
#pragma once
#include "../core/vein_win.h"

typedef struct TreeDir {
    struct TreeDir *parent;
    volatile LONG pending; // itself while it is being read, plus everything below it that is not done
    volatile LONG failed;  // something below it went wrong
    wchar_t *src, *dst;
} TreeDir;

typedef struct Tree Tree;

// What a walk does. Everything runs on worker threads. Unset callbacks are skipped.
typedef struct TreeJob {
    uint32_t (*enter)(Tree *t, TreeDir *d);                                         // before its contents
    uint32_t (*file)(Tree *t, TreeDir *d, const wchar_t *name, uint64_t size, DWORD attrs); // anything that is not walked into
    uint32_t (*leave)(Tree *t, TreeDir *d);                                         // after its contents
    volatile LONG *stop;                                                                    // non-zero ends the walk early
} TreeJob;

struct Tree {
    const TreeJob *job;
    void *ctx;
    // private to tree.c
    SRWLOCK lock;
    CONDITION_VARIABLE more;
    struct TreeItem *top;
    size_t open; // items waiting or being worked on
    Blob failures;
};

// Walks `src` with `threads` threads and waits for the end. `dst` may be NULL; otherwise every
// folder also gets the matching path below it. Failures are records of a u32 code and a path NUL.
void tree_walk(Tree *t, const wchar_t *src, const wchar_t *dst, unsigned threads);
void tree_fail(Tree *t, const wchar_t *path, uint32_t code);
wchar_t *path_join(const wchar_t *dir, const wchar_t *name); // ready for paths past 260 characters
unsigned tree_threads(const wchar_t *path);                  // how many suit the drive of `path`
uint64_t tree_size(const wchar_t *path, volatile LONG *stop);
