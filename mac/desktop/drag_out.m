// The drag of files from the window to any other program.
#import "../core/vein_mac.h"
#include <errno.h>

#define LEFT_BUTTON 1u
#define ICON_SIDE 32.0
#define MOST_SHOWN 8 // the maximum number of icons at the pointer, because more icons only hide each other

@interface VeinDragSource : NSObject <NSDraggingSource>
@end

@implementation VeinDragSource
- (NSDragOperation)draggingSession:(NSDraggingSession *)session sourceOperationMaskForDraggingContext:(NSDraggingContext)context {
    (void)session; (void)context;
    return NSDragOperationCopy | NSDragOperationMove | NSDragOperationLink | NSDragOperationGeneric;
}
- (void)draggingSession:(NSDraggingSession *)session endedAtPoint:(NSPoint)point operation:(NSDragOperation)operation {
    (void)session; (void)point; (void)operation;
    // The window did not receive the release of the button because the drag took it. Send the window a release that matches its press.
    NSEvent *up = [NSEvent mouseEventWithType:NSEventTypeLeftMouseUp location:NSMakePoint(-1, -1) modifierFlags:0 timestamp:NSProcessInfo.processInfo.systemUptime
                                 windowNumber:main_window().windowNumber context:nil eventNumber:0 clickCount:1 pressure:0];
    [NSApp postEvent:up atStart:NO];
}
@end

static NSArray<NSDraggingItem *> *items_of(NSArray<NSURL *> *files, NSPoint at) {
    NSMutableArray *items = [NSMutableArray array];
    for (NSURL *file in files) {
        NSDraggingItem *item = [[NSDraggingItem alloc] initWithPasteboardWriter:file];
        bool shown = items.count < MOST_SHOWN;
        [item setDraggingFrame:NSMakeRect(at.x - ICON_SIDE / 2, at.y - ICON_SIDE / 2, ICON_SIDE, ICON_SIDE) contents:shown ? [NSWorkspace.sharedWorkspace iconForFile:file.path] : nil];
        [items addObject:item];
    }
    return items;
}

// Starts the drag and returns immediately. The watch on the folder shows the changes that the drag makes.
uint32_t vein_drag_out(const uint8_t *list, size_t n) {
    static VeinDragSource *source;
    NSView *view = main_view();
    NSArray *files = urls_of(list, n);
    if (!view || !files.count) return EINVAL;
    if (!source) source = [VeinDragSource new];
    NSPoint in_window = view.window.mouseLocationOutsideOfEventStream;
    NSEvent *drag = [NSEvent mouseEventWithType:NSEventTypeLeftMouseDragged location:in_window modifierFlags:0 timestamp:NSProcessInfo.processInfo.systemUptime
                                   windowNumber:view.window.windowNumber context:nil eventNumber:0 clickCount:1 pressure:1];
    return [view beginDraggingSessionWithItems:items_of(files, [view convertPoint:in_window fromView:nil]) event:drag source:source] ? 0 : EIO;
}

// Tells if a drag leaves this window: 0 no, 1 yes, 2 the user released the button in a different place.
uint32_t vein_drag_leaving(void) {
    NSWindow *window = main_window();
    if (!window) return 0;
    // The window of another program counts as outside, also where it is on top of this window.
    bool outside = [NSWindow windowNumberAtPoint:NSEvent.mouseLocation belowWindowWithWindowNumber:0] != window.windowNumber;
    if (!outside) return 0;
    return NSEvent.pressedMouseButtons & LEFT_BUTTON ? 1 : 2;
}
