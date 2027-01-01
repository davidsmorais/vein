// Files that the user drags in from other programs.
#import "../core/vein_mac.h"
#import <objc/runtime.h>

// Must agree with `App.dropped` in src/actions/inbox.blood.
enum { NOTHING_NEW, HOVERING, LEFT, DROPPED };
enum { LET_VEIN_CHOOSE, COPY, MOVE };

typedef struct DropState { int32_t phase, x, y, effect; } DropState;
static DropState g_drop;
static Blob *g_paths;
static bool g_allowed = true;

static NSArray<NSURL *> *files_of(id<NSDraggingInfo> drag) {
    return [drag.draggingPasteboard readObjectsForClasses:@[NSURL.class] options:@{NSPasteboardURLReadingFileURLsOnlyKey: @YES}];
}

// Option copies and Command moves, as in all of macOS.
static int32_t wanted_effect(void) {
    NSEventModifierFlags held = NSEvent.modifierFlags;
    return held & NSEventModifierFlagOption ? COPY : held & NSEventModifierFlagCommand ? MOVE : LET_VEIN_CHOOSE;
}

static void drop_at(NSView *view, id<NSDraggingInfo> drag, int32_t phase) {
    NSPoint p = [view convertPoint:drag.draggingLocation fromView:nil];
    g_drop = (DropState){phase, (int32_t)p.x, (int32_t)p.y, wanted_effect()};
    vein_wake();
}

// The effect that the pointer shows. Vein itself copies or moves the files after the user drops them.
static NSDragOperation shown_effect(id<NSDraggingInfo> drag) {
    if (!g_allowed) return NSDragOperationNone;
    NSDragOperation can = drag.draggingSourceOperationMask;
    if (can & NSDragOperationGeneric) return NSDragOperationGeneric;
    return can & NSDragOperationMove ? NSDragOperationMove : can & NSDragOperationCopy;
}

static NSDragOperation hovering(id view, SEL _cmd, id<NSDraggingInfo> drag) {
    (void)_cmd;
    drop_at(view, drag, HOVERING);
    return shown_effect(drag);
}

static void left(id view, SEL _cmd, id<NSDraggingInfo> drag) {
    (void)view; (void)_cmd; (void)drag;
    g_drop.phase = LEFT;
    vein_wake();
}

static BOOL dropped(id view, SEL _cmd, id<NSDraggingInfo> drag) {
    (void)_cmd;
    blob_drop(g_paths);
    g_paths = blob_new();
    for (NSURL *file in g_paths ? files_of(drag) : @[]) blob_put_path(g_paths, file.filePathURL ?: file);
    drop_at(view, drag, DROPPED);
    return YES;
}

// Reads and clears the latest state as {phase, x, y, effect}.
void vein_drop_poll(int32_t *out, size_t n) {
    if (n < 4) return;
    memcpy(out, &g_drop, sizeof g_drop);
    g_drop.phase = NOTHING_NEW;
}
uint64_t vein_drop_take(void) {
    Blob *b = g_paths;
    g_paths = NULL;
    return handle_of(b);
}
void vein_drop_allow(uint32_t ok) { g_allowed = ok; }

// The view belongs to Blood and cannot receive drops, so this code adds the methods to it.
void drop_target_start(void) {
    NSView *view = main_view();
    if (!view) return;
    class_addMethod(view.class, @selector(draggingEntered:), (IMP)hovering, "Q@:@");
    class_addMethod(view.class, @selector(draggingUpdated:), (IMP)hovering, "Q@:@");
    class_addMethod(view.class, @selector(draggingExited:), (IMP)left, "v@:@");
    class_addMethod(view.class, @selector(performDragOperation:), (IMP)dropped, "B@:@");
    [view registerForDraggedTypes:@[NSPasteboardTypeFileURL]];
}
