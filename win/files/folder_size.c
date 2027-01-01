// How much a folder holds. The walk runs on a thread of its own, so that a drive that stops
// answering can be left behind.
#include "tree.h"
#include <stdlib.h>

// What `vein_folder_size` answers instead of a size, in step with src/workers/size_lane.blood.
#define SIZE_UNKNOWN UINT64_MAX
#define SIZE_STOPPED (UINT64_MAX - 1)

#define LOOK_FOR_STOP_MS 20

typedef struct {
    wchar_t *path;
    HANDLE done;
    volatile LONG stop;
    volatile LONG holders; // the walk and the one waiting for it
    uint64_t bytes;
} Sizing;

static volatile LONG turn;

static void let_go(Sizing *s) {
    if (InterlockedDecrement(&s->holders)) return;
    if (s->done) CloseHandle(s->done);
    free(s->path);
    free(s);
}

static DWORD WINAPI measure(void *arg) {
    Sizing *s = arg;
    DWORD attrs = GetFileAttributesW(s->path);
    // Links and online folders hold nothing of their own here.
    bool own = attrs != INVALID_FILE_ATTRIBUTES && !(attrs & FILE_ATTRIBUTE_REPARSE_POINT);
    s->bytes = own ? tree_size(s->path, &s->stop) : SIZE_UNKNOWN;
    SetEvent(s->done);
    let_go(s);
    return 0;
}

// The turn to hand to `vein_folder_size`. Ask for it before looking at what there is to do.
uint32_t vein_size_turn(void) { return (uint32_t)InterlockedCompareExchange(&turn, 0, 0); }

// Ends the size being worked out, and any other of this turn.
void vein_size_stop(void) { InterlockedIncrement(&turn); }

// Bytes in the files below `path`. Folders on the network are left alone: walking them is slow for everyone.
uint64_t vein_folder_size(const uint8_t *path, size_t n, uint32_t mine) {
    Sizing *s = calloc(1, sizeof *s);
    if (!s) return SIZE_UNKNOWN;
    s->holders = 1;
    s->path = widen_path(path, n);
    s->done = CreateEventW(NULL, TRUE, FALSE, NULL);
    uint64_t bytes = SIZE_UNKNOWN;
    if (s->path && s->done && !drive_is_remote(s->path)) {
        s->holders = 2;
        HANDLE walk = CreateThread(NULL, 0, measure, s, 0, NULL);
        if (walk) {
            CloseHandle(walk);
            while (WaitForSingleObject(s->done, LOOK_FOR_STOP_MS) == WAIT_TIMEOUT && vein_size_turn() == mine) {}
            if (WaitForSingleObject(s->done, 0) == WAIT_OBJECT_0) bytes = s->bytes;
            else {
                InterlockedExchange(&s->stop, 1);
                bytes = SIZE_STOPPED;
            }
        } else s->holders = 1;
    }
    let_go(s);
    return bytes;
}
