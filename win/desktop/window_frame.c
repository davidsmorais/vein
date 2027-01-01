// The size and the position of the window, to restore them when the program starts again.
#include "../core/vein_win.h"

// The strip at the top of the window that must be on a monitor, in pixels. The user moves the window by this strip.
#define GRIP 40

// Gives x, y, width, height and 1 if the window is maximized. The first four are for the window when it is not maximized.
// Returns 0 when there is no window.
uint32_t vein_window_frame(int32_t *out, uint64_t n) {
    WINDOWPLACEMENT p = {.length = sizeof p};
    if (n < 5 || !g_hwnd || !GetWindowPlacement(g_hwnd, &p)) return 0;
    RECT r = p.rcNormalPosition;
    out[0] = r.left;
    out[1] = r.top;
    out[2] = r.right - r.left;
    out[3] = r.bottom - r.top;
    out[4] = p.showCmd == SW_SHOWMAXIMIZED || (p.showCmd == SW_SHOWMINIMIZED && p.flags & WPF_RESTORETOMAXIMIZED);
    return 1;
}

static bool user_can_reach(RECT r) {
    RECT strip = {r.left + GRIP, r.top, r.right - GRIP, r.top + GRIP};
    return MonitorFromRect(&strip, MONITOR_DEFAULTTONULL) != NULL;
}

// A shortcut can also ask for a maximized window.
static bool shortcut_maximizes(void) {
    STARTUPINFOW s = {.cb = sizeof s};
    GetStartupInfoW(&s);
    return s.dwFlags & STARTF_USESHOWWINDOW && s.wShowWindow == SW_SHOWMAXIMIZED;
}

// Shows the window in a frame of `vein_window_frame`. A width of 0 keeps the usual frame. If the monitor of the frame
// is not connected, only the size changes.
void vein_window_show(const int32_t *frame, uint64_t n) {
    WINDOWPLACEMENT p = {.length = sizeof p};
    if (n < 5 || !g_hwnd) return;
    RECT want = {frame[0], frame[1], frame[0] + frame[2], frame[1] + frame[3]};
    bool sized = frame[2] > 0 && frame[3] > 0, reachable = sized && user_can_reach(want);
    // The first move lets the window use the scale of that monitor before it gets its size.
    if (reachable) SetWindowPos(g_hwnd, NULL, want.left, want.top, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    if (!GetWindowPlacement(g_hwnd, &p)) return;
    RECT *normal = &p.rcNormalPosition;
    if (reachable) *normal = want;
    else if (sized) *normal = (RECT){normal->left, normal->top, normal->left + frame[2], normal->top + frame[3]};
    p.showCmd = frame[4] || shortcut_maximizes() ? SW_SHOWMAXIMIZED : SW_SHOWNORMAL;
    SetWindowPlacement(g_hwnd, &p);
}
