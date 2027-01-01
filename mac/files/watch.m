// Tells the window when a folder that it shows changes, or when a drive connects or disconnects.
#import "../core/vein_mac.h"
#include <CoreServices/CoreServices.h>
#include <limits.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

#define SETTLE_SECONDS 0.15 // groups many events into one refresh

typedef struct Watch { FSEventStreamRef stream; char folder[PATH_MAX]; } Watch;

static Watch g_watches[WATCH_SLOTS];
static atomic_uint_least32_t g_hits;
static dispatch_queue_t g_queue;
static NSArray *g_drive_news;

static void hit(uint32_t bits) {
    atomic_fetch_or(&g_hits, bits);
    vein_wake();
}
uint32_t vein_watch_take(void) { return atomic_exchange(&g_hits, 0); }

// macOS reports all changes below a folder. The window shows only the items directly in it.
static bool is_on_show(const char *folder, const char *path) {
    size_t n = strlen(folder);
    if (strncmp(path, folder, n)) return false;
    const char *rest = path + n;
    while (*rest == '/') rest++;
    const char *slash = strchr(rest, '/');
    return !slash || !slash[1];
}

static void on_events(ConstFSEventStreamRef stream, void *slot, size_t count, void *paths, const FSEventStreamEventFlags *flags, const FSEventStreamEventId *ids) {
    (void)stream; (void)ids;
    size_t i = (size_t)(uintptr_t)slot;
    const FSEventStreamEventFlags lost = kFSEventStreamEventFlagMustScanSubDirs | kFSEventStreamEventFlagRootChanged;
    for (size_t k = 0; k < count; k++)
        if ((flags[k] & lost) || is_on_show(g_watches[i].folder, ((char **)paths)[k])) { hit(1u << i); return; }
}

// Runs on the queue of the events, so no event arrives at the same time.
static void unwatch(Watch *w) {
    if (!w->stream) return;
    FSEventStreamStop(w->stream);
    FSEventStreamInvalidate(w->stream);
    FSEventStreamRelease(w->stream);
    w->stream = NULL;
}

static void watch_folder(uint32_t slot, NSString *path) {
    Watch *w = &g_watches[slot];
    unwatch(w);
    // The events contain the real path, without links.
    if (!path.length || !realpath(path.fileSystemRepresentation, w->folder)) return;
    FSEventStreamContext ctx = {.info = (void *)(uintptr_t)slot};
    w->stream = FSEventStreamCreate(NULL, on_events, &ctx, (__bridge CFArrayRef)@[@(w->folder)], kFSEventStreamEventIdSinceNow, SETTLE_SECONDS,
                                    kFSEventStreamCreateFlagFileEvents | kFSEventStreamCreateFlagWatchRoot);
    if (!w->stream) return;
    FSEventStreamSetDispatchQueue(w->stream, g_queue);
    FSEventStreamStart(w->stream);
}

void vein_watch(uint32_t slot, const uint8_t *path, size_t n) {
    if (slot >= WATCH_SLOTS || !g_queue) return;
    NSString *folder = text_of(path, n);
    dispatch_async(g_queue, ^{ watch_folder(slot, folder); });
}

void watch_start(void) {
    g_queue = dispatch_queue_create("vein.watch", DISPATCH_QUEUE_SERIAL);
    NSNotificationCenter *center = NSWorkspace.sharedWorkspace.notificationCenter;
    NSMutableArray *news = [NSMutableArray array];
    for (NSNotificationName name in @[NSWorkspaceDidMountNotification, NSWorkspaceDidUnmountNotification, NSWorkspaceDidRenameVolumeNotification])
        [news addObject:[center addObserverForName:name object:nil queue:nil usingBlock:^(NSNotification *note) { (void)note; hit(WATCH_DRIVES); }]];
    g_drive_news = news;
}

void watch_stop(void) {
    for (id observer in g_drive_news) [NSWorkspace.sharedWorkspace.notificationCenter removeObserver:observer];
    g_drive_news = nil;
    if (g_queue) dispatch_sync(g_queue, ^{ for (int i = 0; i < WATCH_SLOTS; i++) unwatch(&g_watches[i]); });
    g_queue = nil;
}
