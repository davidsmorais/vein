// The size and the position of the window, to restore them when the program starts again.
#import "../core/vein_mac.h"

// The strip at the top of the window that must be on a screen, in points. The user moves the window by this strip.
#define GRIP 40

// The last frame of the window when it did not fill the screen. macOS does not tell this frame.
static NSRect g_normal;

// Gives x, y, width, height and 1 if the window fills the screen. The first four are for the window when it does not
// fill the screen. Returns 0 when there is no window, or when the window has a space of its own.
uint32_t vein_window_frame(int32_t *out, uint64_t n) {
    NSWindow *window = main_window();
    if (n < 5 || !window || window.styleMask & NSWindowStyleMaskFullScreen) return 0;
    bool zoomed = window.zoomed;
    if (!zoomed) g_normal = window.frame;
    out[0] = (int32_t)g_normal.origin.x;
    out[1] = (int32_t)g_normal.origin.y;
    out[2] = (int32_t)g_normal.size.width;
    out[3] = (int32_t)g_normal.size.height;
    out[4] = zoomed;
    return 1;
}

static bool user_can_reach(NSRect r) {
    NSRect strip = NSMakeRect(NSMinX(r) + GRIP, NSMaxY(r) - GRIP, NSWidth(r) - 2 * GRIP, GRIP);
    for (NSScreen *screen in NSScreen.screens) if (NSIntersectsRect(strip, screen.visibleFrame)) return true;
    return false;
}

// Puts the window in a frame of `vein_window_frame`. A width of 0 keeps the usual frame. If the screen of the frame is
// not connected, only the size changes.
void vein_window_show(const int32_t *frame, uint64_t n) {
    NSWindow *window = main_window();
    if (n < 5 || !window) return;
    NSRect want = NSMakeRect(frame[0], frame[1], frame[2], frame[3]);
    bool sized = frame[2] > 0 && frame[3] > 0;
    if (sized && user_can_reach(want)) [window setFrame:want display:NO];
    else if (sized) [window setFrame:(NSRect){window.frame.origin, want.size} display:NO];
    g_normal = window.frame;
    if (frame[4] && !window.zoomed) [window zoom:nil];
}
