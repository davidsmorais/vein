// A thread that detects changes in a folder that a window shows.
#include "../core/vein_win.h"
#include <ole2.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define WATCH_SLOTS 2
#define DRIVES_EVERY_MS 2000 // the time between two looks for new or removed drives

static HANDLE g_watch_thread, g_watch_ctl;
static SRWLOCK g_watch_lock = SRWLOCK_INIT;
static wchar_t *g_watch_path[WATCH_SLOTS];
static bool g_watch_new[WATCH_SLOTS];
static bool g_watch_quit;
static volatile LONG g_watch_hits;

static DWORD WINAPI watch_main(LPVOID arg) {
    (void)arg;
    DWORD drives = GetLogicalDrives();
    HANDLE dirs[WATCH_SLOTS] = {INVALID_HANDLE_VALUE, INVALID_HANDLE_VALUE};
    for (;;) {
        HANDLE waits[WATCH_SLOTS + 1] = {g_watch_ctl};
        int slot_of[WATCH_SLOTS + 1] = {-1};
        DWORD n = 1;
        for (int i = 0; i < WATCH_SLOTS; i++)
            if (dirs[i] != INVALID_HANDLE_VALUE) { slot_of[n] = i; waits[n++] = dirs[i]; }
        DWORD r = WaitForMultipleObjects(n, waits, FALSE, DRIVES_EVERY_MS);
        // Windows does not send a message for all types of drive. Server drives connect and disconnect without one.
        DWORD now = GetLogicalDrives();
        if (now != drives) { drives = now; watch_hit(WATCH_DRIVES); }
        if (r == WAIT_TIMEOUT) continue;
        if (r == WAIT_OBJECT_0) {
            for (int i = 0; i < WATCH_SLOTS; i++) {
                AcquireSRWLockExclusive(&g_watch_lock);
                bool fresh = g_watch_new[i], quit = g_watch_quit;
                wchar_t *path = fresh ? g_watch_path[i] : NULL;
                if (fresh) { g_watch_path[i] = NULL; g_watch_new[i] = false; }
                ReleaseSRWLockExclusive(&g_watch_lock);
                if ((fresh || quit) && dirs[i] != INVALID_HANDLE_VALUE) {
                    FindCloseChangeNotification(dirs[i]);
                    dirs[i] = INVALID_HANDLE_VALUE;
                }
                if (fresh && path && !quit)
                    dirs[i] = FindFirstChangeNotificationW(path, FALSE,
                        FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME | FILE_NOTIFY_CHANGE_SIZE |
                        FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_ATTRIBUTES);
                free(path);
                if (quit && i == WATCH_SLOTS - 1) return 0;
            }
        } else if (r > WAIT_OBJECT_0 && r < WAIT_OBJECT_0 + n) {
            int slot = slot_of[r - WAIT_OBJECT_0];
            Sleep(150); // let a group of fast changes cause only one refresh
            if (!FindNextChangeNotification(dirs[slot])) {
                FindCloseChangeNotification(dirs[slot]);
                dirs[slot] = INVALID_HANDLE_VALUE;
            }
            watch_hit(1u << slot);
        } else {
            return 1;
        }
    }
}

// An empty path stops the watch of that slot.
void vein_watch(uint32_t slot, const uint8_t *path, size_t n) {
    if (slot >= WATCH_SLOTS || !g_watch_ctl) return;
    wchar_t *w = n ? widen_path(path, n) : NULL;
    AcquireSRWLockExclusive(&g_watch_lock);
    free(g_watch_path[slot]);
    g_watch_path[slot] = w;
    g_watch_new[slot] = true;
    ReleaseSRWLockExclusive(&g_watch_lock);
    SetEvent(g_watch_ctl);
}
uint32_t vein_watch_take(void) { return (uint32_t)InterlockedExchange(&g_watch_hits, 0); }

void watch_hit(uint32_t bits) {
    InterlockedOr(&g_watch_hits, (LONG)bits);
    vein_wake();
}

void watch_start(void) {
    g_watch_ctl = CreateEventW(NULL, FALSE, FALSE, NULL);
    g_watch_thread = CreateThread(NULL, 0, watch_main, NULL, 0, NULL);
}

void watch_stop(void) {
    AcquireSRWLockExclusive(&g_watch_lock);
    g_watch_quit = true;
    ReleaseSRWLockExclusive(&g_watch_lock);
    if (g_watch_ctl) SetEvent(g_watch_ctl);
    if (g_watch_thread) WaitForSingleObject(g_watch_thread, 1000);
}
