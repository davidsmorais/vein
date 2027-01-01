// The small window that replaces the Open dialog of a different program. This file exchanges data
// with that program, and gets pictures from a link, the clipboard or the screen.
// `win/dialog/vein_dialog.c` is the other side of the exchange.
#include "../core/vein_win.h"
#include <objbase.h>
#include <shellapi.h>
#include <shlwapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wincodec.h>
#include <windowsx.h>
#include <winhttp.h>

bool g_picking;
static HWND g_owner;

static uint64_t handle(Blob *b) { return (uint64_t)(uintptr_t)b; }

// ---------------------------------------------------------------- the exchange with the program that asked

// The full request of the program, with a NUL between the parts, in the order that `parse_pick` reads.
uint64_t vein_pick_request(void) {
    g_picking = true;
    Blob *b = blob_new();
    HANDLE in = GetStdHandle(STD_INPUT_HANDLE);
    char buf[4096];
    DWORD got = 0;
    while (b && in && ReadFile(in, buf, sizeof buf, &got, NULL) && got) blob_put(b, buf, got);
    return handle(b);
}

// Puts this window above the window that asked, as a dialog of that window.
void vein_pick_place(uint64_t owner) {
    if (!g_hwnd) return;
    HWND o = (HWND)(uintptr_t)owner;
    if (o && !IsWindow(o)) o = NULL;
    g_owner = o;
    RECT mine, area;
    HMONITOR mon = o ? MonitorFromWindow(o, MONITOR_DEFAULTTONEAREST) : NULL;
    if (!mon) {
        POINT p;
        GetCursorPos(&p);
        mon = MonitorFromPoint(p, MONITOR_DEFAULTTONEAREST);
    }
    MONITORINFO mi = {.cbSize = sizeof mi};
    if (!GetMonitorInfoW(mon, &mi)) return;
    if (o) SetWindowLongPtrW(g_hwnd, GWLP_HWNDPARENT, (LONG_PTR)o);
    // The first move lets the window use the scale of that screen before the code centers the window.
    SetWindowPos(g_hwnd, NULL, mi.rcWork.left, mi.rcWork.top, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    if (!o || IsIconic(o) || !GetWindowRect(o, &area)) area = mi.rcWork;
    GetWindowRect(g_hwnd, &mine);
    LONG w = mine.right - mine.left, h = mine.bottom - mine.top;
    LONG x = (area.left + area.right - w) / 2, y = (area.top + area.bottom - h) / 2;
    x = max(mi.rcWork.left, min(x, mi.rcWork.right - w));
    y = max(mi.rcWork.top, min(y, mi.rcWork.bottom - h));
    // The code shows the window here, because Windows does not bring a hidden window to the front.
    SetWindowPos(g_hwnd, HWND_TOP, x, y, 0, 0, SWP_NOSIZE | SWP_SHOWWINDOW);
    SetForegroundWindow(g_hwnd);
}

// Gives the answer and ends immediately. An incomplete download must not delay the program.
void vein_pick_end(uint32_t code, const uint8_t *answer, size_t n) {
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    for (size_t at = 0; out && at < n;) {
        DWORD wrote = 0;
        if (!WriteFile(out, answer + at, (DWORD)min(n - at, 65536), &wrote, NULL) || !wrote) { code = 3; break; }
        at += wrote;
    }
    // Enable the owner before this window closes. If not, Windows brings a different window to the front.
    if (g_owner) {
        EnableWindow(g_owner, TRUE);
        SetForegroundWindow(g_owner);
    }
    if (g_hwnd) ShowWindow(g_hwnd, SW_HIDE);
    TerminateProcess(GetCurrentProcess(), code);
}

// ---------------------------------------------------------------- the folder for these pictures

static bool uploads_dir(wchar_t *out, size_t cap) {
    wchar_t tmp[MAX_PATH + 1];
    DWORD n = GetTempPathW(MAX_PATH + 1, tmp);
    if (!n || n > MAX_PATH) return false;
    if (swprintf_s(out, cap, L"%lsVeinExplorer", tmp) < 0) return false;
    CreateDirectoryW(out, NULL);
    wcscat_s(out, cap, L"\\uploads");
    return CreateDirectoryW(out, NULL) || GetLastError() == ERROR_ALREADY_EXISTS;
}

// Deletes pictures older than two days. The program that got a picture finished with it long before.
void vein_uploads_tidy(void) {
    wchar_t dir[MAX_PATH * 2], path[MAX_PATH * 3];
    if (!uploads_dir(dir, MAX_PATH * 2)) return;
    swprintf_s(path, MAX_PATH * 3, L"%ls\\*", dir);
    FILETIME now;
    GetSystemTimeAsFileTime(&now);
    uint64_t t = (uint64_t)now.dwHighDateTime << 32 | now.dwLowDateTime;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(path, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        uint64_t made = (uint64_t)fd.ftLastWriteTime.dwHighDateTime << 32 | fd.ftLastWriteTime.dwLowDateTime;
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || made + 2 * 864000000000ull > t) continue;
        swprintf_s(path, MAX_PATH * 3, L"%ls\\%ls", dir, fd.cFileName);
        DeleteFileW(path);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

// Makes an empty file there with the name `stem.ext`. If that name is in use, uses `stem (2).ext` and so on.
static HANDLE upload_file(const wchar_t *stem, const wchar_t *ext, wchar_t *path, size_t cap) {
    wchar_t dir[MAX_PATH * 2];
    if (!uploads_dir(dir, MAX_PATH * 2)) return INVALID_HANDLE_VALUE;
    for (int i = 1; i < 1000; i++) {
        if (i == 1) swprintf_s(path, cap, L"%ls\\%ls.%ls", dir, stem, ext);
        else swprintf_s(path, cap, L"%ls\\%ls (%d).%ls", dir, stem, i, ext);
        HANDLE f = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
        if (f != INVALID_HANDLE_VALUE || GetLastError() != ERROR_FILE_EXISTS) return f;
    }
    return INVALID_HANDLE_VALUE;
}

static bool write_upload(const wchar_t *stem, const wchar_t *ext, const uint8_t *data, size_t n, wchar_t *path, size_t cap) {
    HANDLE f = upload_file(stem, ext, path, cap);
    if (f == INVALID_HANDLE_VALUE) return false;
    DWORD wrote = 0;
    bool ok = n <= MAXDWORD && WriteFile(f, data, (DWORD)n, &wrote, NULL) && wrote == n;
    CloseHandle(f);
    if (!ok) DeleteFileW(path);
    return ok;
}

static void shot_name(wchar_t *out, size_t cap) {
    SYSTEMTIME t;
    GetLocalTime(&t);
    swprintf_s(out, cap, L"Screenshot %04d-%02d-%02d %02d%02d%02d", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
}

// The answers of the functions below: 'F' and the path of the file, or 'E' and the error text. 0
// means that the user canceled.
static uint64_t answer(char kind, const wchar_t *text) {
    Blob *b = blob_new();
    if (b) {
        blob_put(b, &kind, 1);
        blob_put_wide(b, text);
    }
    return handle(b);
}

// ---------------------------------------------------------------- how to save a picture as PNG

static bool save_png(IWICImagingFactory *wic, IWICBitmapSource *src, wchar_t *path, size_t cap) {
    wchar_t name[64];
    shot_name(name, 64);
    HANDLE f = upload_file(name, L"png", path, cap);
    if (f == INVALID_HANDLE_VALUE) return false;
    CloseHandle(f);
    IWICStream *out = NULL;
    IWICBitmapEncoder *enc = NULL;
    IWICBitmapFrameEncode *frame = NULL;
    IWICBitmapSource *rgb = NULL;
    HRESULT hr = IWICImagingFactory_CreateStream(wic, &out);
    if (SUCCEEDED(hr)) hr = IWICStream_InitializeFromFilename(out, path, GENERIC_WRITE);
    if (SUCCEEDED(hr)) hr = IWICImagingFactory_CreateEncoder(wic, &GUID_ContainerFormatPng, NULL, &enc);
    if (SUCCEEDED(hr)) hr = IWICBitmapEncoder_Initialize(enc, (IStream *)out, WICBitmapEncoderNoCache);
    if (SUCCEEDED(hr)) hr = IWICBitmapEncoder_CreateNewFrame(enc, &frame, NULL);
    if (SUCCEEDED(hr)) hr = IWICBitmapFrameEncode_Initialize(frame, NULL);
    if (SUCCEEDED(hr)) hr = WICConvertBitmapSource(&GUID_WICPixelFormat24bppBGR, src, &rgb);
    WICPixelFormatGUID want = GUID_WICPixelFormat24bppBGR;
    if (SUCCEEDED(hr)) hr = IWICBitmapFrameEncode_SetPixelFormat(frame, &want);
    if (SUCCEEDED(hr)) hr = IWICBitmapFrameEncode_WriteSource(frame, rgb, NULL);
    if (SUCCEEDED(hr)) hr = IWICBitmapFrameEncode_Commit(frame);
    if (SUCCEEDED(hr)) hr = IWICBitmapEncoder_Commit(enc);
    if (rgb) IWICBitmapSource_Release(rgb);
    if (frame) IWICBitmapFrameEncode_Release(frame);
    if (enc) IWICBitmapEncoder_Release(enc);
    if (out) IWICStream_Release(out);
    if (FAILED(hr)) DeleteFileW(path);
    return SUCCEEDED(hr);
}

static IWICImagingFactory *wic_open(void) {
    IWICImagingFactory *wic = NULL;
    CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory, (void **)&wic);
    return wic;
}

static bool save_bitmap(HBITMAP bmp, wchar_t *path, size_t cap) {
    HRESULT init = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    IWICImagingFactory *wic = wic_open();
    IWICBitmap *src = NULL;
    bool ok = wic && SUCCEEDED(IWICImagingFactory_CreateBitmapFromHBITMAP(wic, bmp, NULL, WICBitmapIgnoreAlpha, &src)) &&
              save_png(wic, (IWICBitmapSource *)src, path, cap);
    if (src) IWICBitmap_Release(src);
    if (wic) IWICImagingFactory_Release(wic);
    if (SUCCEEDED(init)) CoUninitialize();
    return ok;
}

// ---------------------------------------------------------------- the clipboard

static UINT png_format(void) { return RegisterClipboardFormatW(L"PNG"); }

uint32_t vein_clip_has_image(void) { return IsClipboardFormatAvailable(CF_BITMAP) || IsClipboardFormatAvailable(png_format()); }

static bool clip_open(void) {
    // Another program can have the clipboard open for a moment.
    for (int i = 0; i < 10; i++) {
        if (OpenClipboard(NULL)) return true;
        Sleep(20);
    }
    return false;
}

uint64_t vein_clip_text(void) {
    if (!IsClipboardFormatAvailable(CF_UNICODETEXT) || !clip_open()) return 0;
    Blob *b = NULL;
    HANDLE h = GetClipboardData(CF_UNICODETEXT);
    const wchar_t *w = h ? GlobalLock(h) : NULL;
    if (w) {
        if (GlobalSize(h) <= 1 << 20 && (b = blob_new())) blob_put_wide(b, w);
        GlobalUnlock(h);
    }
    CloseClipboard();
    return handle(b);
}

uint64_t vein_clip_image(void) {
    if (!clip_open()) return answer('E', L"Another program uses the clipboard.");
    wchar_t path[MAX_PATH * 3], name[64];
    bool ok = false;
    // A PNG that is already on the clipboard keeps its transparency.
    HANDLE h = GetClipboardData(png_format());
    const uint8_t *p = h ? GlobalLock(h) : NULL;
    if (p) {
        shot_name(name, 64);
        if (GlobalSize(h) > 8 && !memcmp(p, "\x89PNG", 4)) ok = write_upload(name, L"png", p, GlobalSize(h), path, MAX_PATH * 3);
        GlobalUnlock(h);
    }
    HBITMAP bmp = ok ? NULL : (HBITMAP)GetClipboardData(CF_BITMAP);
    if (bmp) ok = save_bitmap(bmp, path, MAX_PATH * 3);
    CloseClipboard();
    return ok ? answer('F', path) : answer('E', L"Cannot save the picture of the clipboard.");
}

// ---------------------------------------------------------------- how to take a screenshot

typedef struct Snip {
    HDC full, dim;
    int w, h;
    POINT from, to;
    bool dragging, done, taken;
} Snip;

static RECT snip_rect(const Snip *s) {
    RECT r = {min(s->from.x, s->to.x), min(s->from.y, s->to.y), max(s->from.x, s->to.x), max(s->from.y, s->to.y)};
    return r;
}

static LRESULT CALLBACK snip_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    Snip *s = (Snip *)GetWindowLongPtrW(h, GWLP_USERDATA);
    if (!s) return DefWindowProcW(h, msg, wp, lp);
    POINT p = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
    switch (msg) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        // The code draws off screen first, so that the box does not flicker when it grows.
        RECT c = ps.rcPaint, r = snip_rect(s);
        int w = c.right - c.left, t = c.bottom - c.top;
        HDC mem = CreateCompatibleDC(dc);
        HBITMAP bmp = CreateCompatibleBitmap(dc, max(w, 1), max(t, 1));
        HGDIOBJ old = SelectObject(mem, bmp);
        BitBlt(mem, 0, 0, w, t, s->dim, c.left, c.top, SRCCOPY);
        if (s->dragging) {
            BitBlt(mem, r.left - c.left, r.top - c.top, r.right - r.left, r.bottom - r.top, s->full, r.left, r.top, SRCCOPY);
            RECT edge = {r.left - c.left - 1, r.top - c.top - 1, r.right - c.left + 1, r.bottom - c.top + 1};
            HBRUSH red = CreateSolidBrush(RGB(0xd4, 0x21, 0x3d));
            FrameRect(mem, &edge, red);
            DeleteObject(red);
        }
        BitBlt(dc, c.left, c.top, w, t, mem, 0, 0, SRCCOPY);
        SelectObject(mem, old);
        DeleteObject(bmp);
        DeleteDC(mem);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_LBUTTONDOWN:
        s->from = s->to = p;
        s->dragging = true;
        SetCapture(h);
        return 0;
    case WM_MOUSEMOVE:
        if (s->dragging) {
            RECT was = snip_rect(s), now, both;
            s->to.x = max(0, min(p.x, s->w));
            s->to.y = max(0, min(p.y, s->h));
            now = snip_rect(s);
            both = (RECT){min(was.left, now.left) - 1, min(was.top, now.top) - 1, max(was.right, now.right) + 1, max(was.bottom, now.bottom) + 1};
            InvalidateRect(h, &both, FALSE);
        }
        return 0;
    case WM_LBUTTONUP:
        if (s->dragging) {
            s->to.x = max(0, min(p.x, s->w));
            s->to.y = max(0, min(p.y, s->h));
            RECT r = snip_rect(s);
            ReleaseCapture();
            s->dragging = false;
            // A click without a drag does not make a picture.
            s->taken = s->done = r.right - r.left > 3 && r.bottom - r.top > 3;
            InvalidateRect(h, NULL, FALSE);
        }
        return 0;
    case WM_KEYDOWN:
        if (wp == VK_ESCAPE) s->done = true;
        return 0;
    case WM_RBUTTONUP:
    case WM_CLOSE:
        s->done = true;
        return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

static HDC screen_copy(HDC screen, int x, int y, int w, int h, HBITMAP *bmp) {
    HDC dc = CreateCompatibleDC(screen);
    *bmp = CreateCompatibleBitmap(screen, w, h);
    if (!dc || !*bmp) return dc;
    SelectObject(dc, *bmp);
    BitBlt(dc, 0, 0, w, h, screen, x, y, SRCCOPY | CAPTUREBLT);
    return dc;
}

// Freezes the screen and lets the user drag a box on it. Operates on a worker thread, with its own
// window and message loop.
uint64_t vein_snip(void) {
    DPI_AWARENESS_CONTEXT was = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (g_hwnd) ShowWindow(g_hwnd, SW_HIDE);
    Sleep(250); // until the window fades from the screen
    int x = GetSystemMetrics(SM_XVIRTUALSCREEN), y = GetSystemMetrics(SM_YVIRTUALSCREEN);
    Snip s = {.w = GetSystemMetrics(SM_CXVIRTUALSCREEN), .h = GetSystemMetrics(SM_CYVIRTUALSCREEN)};
    HDC screen = GetDC(NULL);
    HBITMAP full = NULL, dim = NULL;
    s.full = screen_copy(screen, x, y, s.w, s.h, &full);
    s.dim = screen_copy(screen, x, y, s.w, s.h, &dim);
    HWND h = NULL;
    if (s.full && s.dim && full && dim) {
        HDC black = CreateCompatibleDC(screen);
        HBITMAP dot = CreateCompatibleBitmap(screen, 1, 1);
        HGDIOBJ old = SelectObject(black, dot);
        SetPixel(black, 0, 0, RGB(8, 3, 4));
        BLENDFUNCTION half = {AC_SRC_OVER, 0, 110, 0};
        AlphaBlend(s.dim, 0, 0, s.w, s.h, black, 0, 0, 1, 1, half);
        SelectObject(black, old);
        DeleteObject(dot);
        DeleteDC(black);
        WNDCLASSW wc = {.lpfnWndProc = snip_proc, .hInstance = GetModuleHandleW(NULL), .lpszClassName = L"VeinExplorerSnip", .hCursor = LoadCursorW(NULL, IDC_CROSS)};
        RegisterClassW(&wc);
        h = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, wc.lpszClassName, L"Take a screenshot", WS_POPUP, x, y, s.w, s.h, NULL, NULL, wc.hInstance, NULL);
    }
    if (h) {
        SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)&s);
        ShowWindow(h, SW_SHOW);
        SetForegroundWindow(h);
        SetFocus(h);
        MSG m;
        while (!s.done && GetMessageW(&m, NULL, 0, 0) > 0) DispatchMessageW(&m);
        SetWindowLongPtrW(h, GWLP_USERDATA, 0);
    }
    uint64_t out = h ? 0 : answer('E', L"Cannot make the screenshot.");
    if (s.taken) {
        RECT r = snip_rect(&s);
        HBITMAP cut = NULL;
        HDC part = screen_copy(s.full, r.left, r.top, r.right - r.left, r.bottom - r.top, &cut);
        wchar_t path[MAX_PATH * 3];
        DeleteDC(part);
        out = cut && save_bitmap(cut, path, MAX_PATH * 3) ? answer('F', path) : answer('E', L"Cannot save the screenshot.");
        DeleteObject(cut);
    }
    if (g_hwnd) {
        ShowWindow(g_hwnd, SW_SHOW);
        SetForegroundWindow(g_hwnd);
    }
    if (h) DestroyWindow(h);
    DeleteDC(s.full);
    DeleteDC(s.dim);
    DeleteObject(full);
    DeleteObject(dim);
    ReleaseDC(NULL, screen);
    if (was) SetThreadDpiAwarenessContext(was);
    return out;
}

// ---------------------------------------------------------------- pictures from the web

#define FETCH_MAX (64u << 20)

static const struct { const wchar_t *type, *ext; } k_types[] = {
    {L"image/png", L"png"}, {L"image/jpeg", L"jpg"}, {L"image/jpg", L"jpg"}, {L"image/gif", L"gif"}, {L"image/webp", L"webp"},
    {L"image/avif", L"avif"}, {L"image/bmp", L"bmp"}, {L"image/svg+xml", L"svg"}, {L"image/tiff", L"tiff"},
    {L"image/x-icon", L"ico"}, {L"image/vnd.microsoft.icon", L"ico"}, {L"image/heic", L"heic"},
};

// Some servers send pictures but do not give their type. The first bytes give the type.
static const wchar_t *sniff(const uint8_t *p, size_t n) {
    if (n >= 8 && !memcmp(p, "\x89PNG\r\n\x1a\n", 8)) return L"png";
    if (n >= 3 && !memcmp(p, "\xff\xd8\xff", 3)) return L"jpg";
    if (n >= 6 && (!memcmp(p, "GIF87a", 6) || !memcmp(p, "GIF89a", 6))) return L"gif";
    if (n >= 12 && !memcmp(p, "RIFF", 4) && !memcmp(p + 8, "WEBP", 4)) return L"webp";
    if (n >= 12 && !memcmp(p + 4, "ftypavif", 8)) return L"avif";
    if (n >= 2 && !memcmp(p, "BM", 2)) return L"bmp";
    return NULL;
}

// A file name from the last part of the link's path, without its extension.
static void url_stem(const wchar_t *path, wchar_t *out, size_t cap) {
    wchar_t part[2048];
    wcsncpy_s(part, 2048, path, _TRUNCATE);
    part[wcscspn(part, L"?#")] = 0;
    DWORD n = 2048;
    UrlUnescapeW(part, NULL, &n, URL_UNESCAPE_INPLACE | URL_UNESCAPE_AS_UTF8);
    const wchar_t *name = part;
    for (const wchar_t *c = part; *c; c++) if (*c == L'/' || *c == L'\\') name = c + 1;
    size_t k = 0;
    for (; *name && k + 1 < cap; name++) out[k++] = *name < 32 || wcschr(L"<>:\"/\\|?*", *name) ? L'_' : *name;
    out[k] = 0;
    PathRemoveExtensionW(out);
    for (k = wcslen(out); k && (out[k - 1] == L' ' || out[k - 1] == L'.');) out[--k] = 0;
    // Windows does not accept names such as `con`, so each short name gets a prefix.
    if (k < 5) {
        wchar_t keep[8];
        wcscpy_s(keep, 8, out);
        swprintf_s(out, cap, k ? L"image %ls" : L"image", keep);
    }
}

static uint64_t fetch_with(HINTERNET req, const wchar_t *path) {
    if (!WinHttpSendRequest(req, WINHTTP_NO_ADDITIONAL_HEADERS, 0, NULL, 0, 0, 0) || !WinHttpReceiveResponse(req, NULL)) {
        switch (GetLastError()) {
        case ERROR_WINHTTP_NAME_NOT_RESOLVED: return answer('E', L"Cannot find that site.");
        case ERROR_WINHTTP_TIMEOUT: return answer('E', L"The site did not answer in time.");
        case ERROR_WINHTTP_SECURE_FAILURE: return answer('E', L"The security certificate of the site is not valid.");
        }
        return answer('E', L"Cannot connect to the site.");
    }
    DWORD status = 0, size = sizeof status;
    WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, NULL, &status, &size, NULL);
    if (status != 200) {
        wchar_t why[80];
        swprintf_s(why, 80, status == 404 ? L"That address does not contain data." : L"The site refused it (error %lu).", status);
        return answer('E', why);
    }
    wchar_t type[128] = L"";
    size = sizeof type;
    WinHttpQueryHeaders(req, WINHTTP_QUERY_CONTENT_TYPE, NULL, type, &size, NULL);
    type[wcscspn(type, L"; ")] = 0;
    const wchar_t *ext = NULL;
    for (size_t i = 0; i < sizeof k_types / sizeof k_types[0]; i++) if (!_wcsicmp(type, k_types[i].type)) ext = k_types[i].ext;
    if (!ext && !_wcsnicmp(type, L"text/", 5)) return answer('E', L"That link is a web page, not a picture. Copy the address of the picture.");
    Blob *b = blob_new();
    if (!b) return 0;
    uint8_t buf[16384];
    DWORD got = 0;
    BOOL ok = TRUE;
    while ((ok = WinHttpReadData(req, buf, sizeof buf, &got)) && got && b->len <= FETCH_MAX) ok = blob_put(b, buf, got);
    uint64_t out = 0;
    wchar_t stem[100], file[MAX_PATH * 3];
    if (!ext) ext = sniff(b->data, b->len);
    url_stem(path, stem, 100);
    if (!ok) out = answer('E', L"The download stopped before the end.");
    else if (b->len > FETCH_MAX) out = answer('E', L"That picture is larger than 64 MB.");
    else if (!ext || !b->len) out = answer('E', L"That link is not a picture.");
    else if (write_upload(stem, ext, b->data, b->len, file, MAX_PATH * 3)) out = answer('F', file);
    else out = answer('E', L"Cannot save the picture.");
    blob_drop(b);
    return out;
}

// Downloads one picture through http or https.
uint64_t vein_fetch(const uint8_t *url, size_t n) {
    wchar_t *w = widen(url, n);
    wchar_t host[256], path[4096];
    URL_COMPONENTSW u = {.dwStructSize = sizeof u, .lpszHostName = host, .dwHostNameLength = 256, .lpszUrlPath = path, .dwUrlPathLength = 4096};
    // The code gives no buffer for the ?query part, so that part stays at the end of the path.
    if (!w || !WinHttpCrackUrl(w, 0, 0, &u) || !host[0]) { free(w); return answer('E', L"That link is not complete."); }
    free(w);
    uint64_t out = 0;
    HINTERNET net = WinHttpOpen(L"VeinExplorer", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (net) WinHttpSetTimeouts(net, 10000, 10000, 15000, 20000);
    HINTERNET con = net ? WinHttpConnect(net, host, u.nPort, 0) : NULL;
    path[wcscspn(path, L"#")] = 0;
    HINTERNET req = con ? WinHttpOpenRequest(con, L"GET", path, NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                             u.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0) : NULL;
    out = req ? fetch_with(req, path) : answer('E', L"Cannot connect to the site.");
    if (req) WinHttpCloseHandle(req);
    if (con) WinHttpCloseHandle(con);
    if (net) WinHttpCloseHandle(net);
    return out;
}
