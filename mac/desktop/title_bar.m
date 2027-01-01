// The toolbar of Vein is the title bar. The user can drag the window by all parts of it that are not controls.
#import "../core/vein_mac.h"
#import <objc/runtime.h>

#define MAX_CONTROLS 32

static CGFloat g_height;
static NSRect g_controls[MAX_CONTROLS];
static size_t g_control_count;
static id g_monitor;

// `controls` contains x, y, width and height in points, from the top left.
void vein_title_bar(uint32_t height, const int32_t *controls, uint64_t n) {
    g_height = height;
    g_control_count = MIN(n / 4, (uint64_t)MAX_CONTROLS);
    for (size_t i = 0; i < g_control_count; i++, controls += 4) g_controls[i] = NSMakeRect(controls[0], controls[1], controls[2], controls[3]);
}

static bool is_bare_bar(NSPoint p) {
    if (p.y >= g_height) return false;
    for (size_t i = 0; i < g_control_count; i++) if (NSPointInRect(p, g_controls[i])) return false;
    return true;
}

static bool is_on_traffic_light(NSWindow *window, NSEvent *event) {
    for (NSWindowButton kind = NSWindowCloseButton; kind <= NSWindowZoomButton; kind++) {
        NSButton *light = [window standardWindowButton:kind];
        if (light && NSPointInRect([light convertPoint:event.locationInWindow fromView:nil], light.bounds)) return true;
    }
    return false;
}

// The user sets the result of a double click in System Settings.
static void double_clicked(NSWindow *window) {
    NSString *wish = [NSUserDefaults.standardUserDefaults stringForKey:@"AppleActionOnDoubleClick"];
    if ([wish isEqualToString:@"Minimize"]) [window performMiniaturize:nil];
    else if (![wish isEqualToString:@"None"]) [window performZoom:nil];
}

static NSEvent *on_press(NSEvent *event) {
    NSWindow *window = main_window();
    if (!window || event.window != window || window.attachedSheet) return event;
    NSPoint p = [main_view() convertPoint:event.locationInWindow fromView:nil];
    bool bare = is_bare_bar(p) && !is_on_traffic_light(window, event);
    // macOS moves a window by the strip where the title usually is, and the controls are partly in that strip.
    window.movable = bare || p.y >= g_height;
    if (!bare) return event;
    if (event.clickCount == 2) double_clicked(window); else [window performWindowDragWithEvent:event];
    return nil;
}

static BOOL never(id self, SEL _cmd) { (void)self; (void)_cmd; return NO; }

void title_bar_start(void) {
    NSView *view = main_view();
    if (!view) return;
    // Without this, macOS drags the window by all the content that Blood draws in it.
    class_addMethod(view.class, @selector(mouseDownCanMoveWindow), (IMP)never, "B@:");
    g_monitor = [NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskLeftMouseDown handler:^NSEvent *(NSEvent *event) { return on_press(event); }];
}

void title_bar_stop(void) {
    if (g_monitor) [NSEvent removeMonitor:g_monitor];
    g_monitor = nil;
}
