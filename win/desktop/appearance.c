// The title bar, the opacity and the Windows accent color.
#include "../core/vein_win.h"
#include <dwmapi.h>
#include <ole2.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// The `ui` package of Blood supplies this. It is linked into the same program.
extern uint32_t blood_win_set_window_opacity(void *hwnd, float alpha);

// The size in pixels of the monitor that shows most of the window.
uint64_t vein_monitor(void) {
    MONITORINFO info = {.cbSize = sizeof info};
    if (!g_hwnd || !GetMonitorInfoW(MonitorFromWindow(g_hwnd, MONITOR_DEFAULTTONEAREST), &info)) return 0;
    RECT r = info.rcMonitor;
    return (uint64_t)(uint32_t)(r.right - r.left) | (uint64_t)(uint32_t)(r.bottom - r.top) << 32;
}

void vein_opacity(uint32_t percent) {
    if (g_hwnd) blood_win_set_window_opacity(g_hwnd, (float)percent / 100.0f);
}

extern uint32_t blood_win_set_titlebar(void *hwnd, float height, uint32_t flags, const float *rects, uint32_t count);

// The toolbar of Vein is the title bar of the window. The user can drag the window by all parts
// that are not
// `controls`. Each control is x, y, width and height, in points.
void vein_title_bar(uint32_t height, const int32_t *controls, uint64_t n) {
    float rects[64 * 4];
    if (n > 64 * 4) n = 64 * 4;
    for (uint64_t i = 0; i < n; i++) rects[i] = (float)controls[i];
    if (g_hwnd) blood_win_set_titlebar(g_hwnd, (float)height, 0, rects, (uint32_t)(n / 4));
}

// The Windows accent color as 0xRRGGBB.
uint32_t vein_accent(void) {
    DWORD v = 0, size = sizeof v;
    // Windows stores it as 0xAABBGGRR.
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\DWM", L"AccentColor", RRF_RT_REG_DWORD, NULL, &v, &size) == ERROR_SUCCESS)
        return (v & 0xFF) << 16 | (v & 0xFF00) | (v >> 16 & 0xFF);
    BOOL opaque = FALSE;
    return SUCCEEDED(DwmGetColorizationColor(&v, &opaque)) ? v & 0xFFFFFF : 0x0078D4;
}

// Colors the title bar to match the theme. Colors are 0xRRGGBB. Windows 10 ignores all values but the
// first.
// With `see`, the title bar and the transparent parts of the window blur the contents behind them.
void vein_caption(uint32_t light, uint32_t back, uint32_t text, uint32_t see) {
    if (!g_hwnd) return;
    BOOL dark = !light;
    COLORREF b = RGB(back >> 16 & 255, back >> 8 & 255, back & 255), t = RGB(text >> 16 & 255, text >> 8 & 255, text & 255);
    DwmSetWindowAttribute(g_hwnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof dark);
    int material = see ? 3 /* acrylic */ : 2 /* Mica, the default of the toolkit */;
    DwmSetWindowAttribute(g_hwnd, 38 /* DWMWA_SYSTEMBACKDROP_TYPE */, &material, sizeof material);
    if (see) b = 0xFFFFFFFE; // DWMWA_COLOR_NONE
    DwmSetWindowAttribute(g_hwnd, 35 /* DWMWA_CAPTION_COLOR */, &b, sizeof b);
    DwmSetWindowAttribute(g_hwnd, 36 /* DWMWA_TEXT_COLOR */, &t, sizeof t);
}


// Windows gives little more data about its look than the accent color, and has no menus at the top of the screen.
uint32_t vein_system_colors(uint32_t *out, size_t n) { (void)out; (void)n; return 0; }
void vein_menu_bar(const uint8_t *words, size_t n) { (void)words; (void)n; }
