// The icon that Windows shows for a file: the icon of the program that opens it, or its own icon.
#include "../core/vein_win.h"
#include <ole2.h>
#include <commctrl.h>
#include <commoncontrols.h>
#include <shellapi.h>
#include <shlobj.h>
#include <stdlib.h>

// The list with the largest icons pads smaller icons. They are in this corner of an empty square.
#define PADDED 48

// The position of the icon in the system lists, or -1. Without `own`, the function reads only the
// name. Thus, it does not touch the file, and the file can be absent.
static int icon_index(const wchar_t *path, bool own) {
    SHFILEINFOW info = {0};
    UINT how = SHGFI_SYSICONINDEX | (own ? 0 : SHGFI_USEFILEATTRIBUTES);
    return SHGetFileInfoW(path, FILE_ATTRIBUTE_NORMAL, &info, sizeof info, how) ? info.iIcon : -1;
}

// True if this is the picture for an item without an icon: a type that no program has, or a bare program.
static bool says_nothing(int index) {
    return index < 0 || index == icon_index(L"x.vein-no-such-type", false) || index == icon_index(L"x.exe", false);
}

static HICON take_icon(int index, uint32_t px) {
    int list = px <= 16 ? SHIL_SMALL : px <= 32 ? SHIL_LARGE : px <= 48 ? SHIL_EXTRALARGE : SHIL_JUMBO;
    IImageList *icons = NULL;
    HICON icon = NULL;
    if (FAILED(SHGetImageList(list, &IID_IImageList, (void **)&icons))) return NULL;
    IImageList_GetIcon(icons, index, ILD_TRANSPARENT, &icon);
    IImageList_Release(icons);
    return icon;
}

static uint32_t *bitmap_bits(HBITMAP bmp, int w, int h) {
    uint32_t *bits = calloc((size_t)w * h, 4);
    BITMAPINFO info = {.bmiHeader = {.biSize = sizeof(BITMAPINFOHEADER), .biWidth = w, .biHeight = -h, .biPlanes = 1, .biBitCount = 32}};
    HDC dc = GetDC(NULL);
    bool ok = bits && GetDIBits(dc, bmp, 0, (UINT)h, bits, &info, DIB_RGB_COLORS);
    ReleaseDC(NULL, dc);
    if (ok) return bits;
    free(bits);
    return NULL;
}

// Old icons have no alpha channel. A second picture tells which pixels are empty.
static void add_alpha(uint32_t *bits, HBITMAP mask, int side) {
    size_t n = (size_t)side * side;
    for (size_t i = 0; i < n; i++) if (bits[i] >> 24) return;
    uint32_t *empty = mask ? bitmap_bits(mask, side, side) : NULL;
    for (size_t i = 0; i < n; i++) if (!empty || !(empty[i] & 0xffffff)) bits[i] |= 0xff000000;
    free(empty);
}

// The side of the square that the icon uses: all of it, or only the corner if the icon is small and padded.
static int used_side(const uint32_t *bits, int side) {
    if (side <= PADDED) return side;
    for (int y = 0; y < side; y++)
        for (int x = 0; x < side; x++)
            if ((x >= PADDED || y >= PADDED) && bits[y * side + x] >> 24) return side;
    return PADDED;
}

// u32 side, and that many rows of RGBA pixels.
static void put_icon(Blob *b, HICON icon) {
    ICONINFO parts = {0};
    BITMAP is = {0};
    if (!GetIconInfo(icon, &parts)) return;
    int side = parts.hbmColor && GetObjectW(parts.hbmColor, sizeof is, &is) ? is.bmWidth : 0;
    uint32_t *bits = side > 0 && side == is.bmHeight ? bitmap_bits(parts.hbmColor, side, side) : NULL;
    if (bits) {
        add_alpha(bits, parts.hbmMask, side);
        uint32_t used = (uint32_t)used_side(bits, side);
        blob_put(b, &used, 4);
        for (uint32_t y = 0; y < used; y++) {
            uint32_t *row = bits + (size_t)y * side;
            for (uint32_t x = 0; x < used; x++) row[x] = (row[x] & 0xff00ff00) | (row[x] >> 16 & 255) | (row[x] & 255) << 16;
            blob_put(b, row, used * 4);
        }
    }
    free(bits);
    if (parts.hbmColor) DeleteObject(parts.hbmColor);
    if (parts.hbmMask) DeleteObject(parts.hbmMask);
}

// The icon for `path`, at least `px` wide if there is one that large. With `own`, the function reads
// the file itself. Without it, the function uses only the file type. Returns 0 when there is no useful
// icon.
uint64_t vein_file_icon(const uint8_t *path, size_t n, uint32_t px, uint32_t own) {
    static _Thread_local bool ready; // the shell must have COM on each thread that calls it
    if (!ready) ready = SUCCEEDED(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
    wchar_t *w = widen(path, n);
    if (!w) return 0;
    // A drive that sleeps would delay all the icons after this one.
    int index = icon_index(w, own && drive_awake(w));
    free(w);
    HICON icon = says_nothing(index) ? NULL : take_icon(index, px);
    if (!icon) return 0;
    Blob *b = blob_new();
    if (b) put_icon(b, icon);
    DestroyIcon(icon);
    return (uint64_t)(uintptr_t)b;
}
