// Win32 and COM glue for VeinExplorer. Everything here is something Blood cannot call directly:
// COM objects (Recycle Bin, OLE drag and drop), callbacks (CopyFileEx) and a watcher thread.
// All strings cross the boundary as UTF-8. Path lists are NUL separated.
#include <windows.h>
#include <ole2.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <propsys.h>
#include <dwmapi.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "vein_win.h"

// Provided by Blood's `ui` package, linked into the same program.
extern uint64_t blood_ui_post_event(uint64_t host, uint64_t kind, uint64_t mods, int64_t a, int64_t b);
extern void *ui_win_hwnd_for_host(uint64_t host);
extern uint32_t blood_win_set_window_opacity(void *hwnd, float alpha);

#define EV_HOTKEY 11u
#define WAKE_ID 77
#define WATCH_SLOTS 2

static uint64_t g_host;
HWND g_hwnd;
static volatile LONG g_wake_pending;

// ---------------------------------------------------------------- strings and blobs

bool blob_put(Blob *b, const void *src, size_t n) {
    if (b->len + n > b->cap) {
        size_t cap = b->cap ? b->cap * 2 : 4096;
        while (cap < b->len + n) cap *= 2;
        uint8_t *p = realloc(b->data, cap);
        if (!p) return false;
        b->data = p;
        b->cap = cap;
    }
    if (n) memcpy(b->data + b->len, src, n);
    b->len += n;
    return true;
}

bool blob_put_wide(Blob *b, const wchar_t *w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL);
    if (n <= 0) return false;
    char *tmp = malloc((size_t)n);
    if (!tmp) return false;
    WideCharToMultiByte(CP_UTF8, 0, w, -1, tmp, n, NULL, NULL);
    bool ok = blob_put(b, tmp, (size_t)n); // keeps the NUL as the separator
    free(tmp);
    return ok;
}

Blob *blob_new(void) { return calloc(1, sizeof(Blob)); }

void blob_drop(Blob *b) {
    if (!b) return;
    free(b->data);
    free(b);
}

uint64_t vein_blob_len(uint64_t h) { return h ? ((Blob *)(uintptr_t)h)->len : 0; }

// Copies the blob out and frees it.
void vein_blob_take(uint64_t h, uint8_t *out, size_t cap) {
    Blob *b = (Blob *)(uintptr_t)h;
    if (!b) return;
    size_t n = b->len < cap ? b->len : cap;
    if (n) memcpy(out, b->data, n);
    blob_drop(b);
}

wchar_t *widen(const uint8_t *s, size_t n) {
    int wn = n ? MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, (const char *)s, (int)n, NULL, 0) : 0;
    if (n && wn <= 0) return NULL;
    wchar_t *w = calloc((size_t)wn + 1, sizeof(wchar_t));
    if (w && wn) MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, (const char *)s, (int)n, w, wn);
    return w;
}

// Like widen, plus the \\?\ prefix that lifts the 260 character limit when it is needed.
static wchar_t *widen_path(const uint8_t *s, size_t n) {
    wchar_t *w = widen(s, n);
    if (!w) return NULL;
    size_t len = wcslen(w);
    if (len < 240 || wcsncmp(w, L"\\\\?\\", 4) == 0) return w;
    bool unc = w[0] == L'\\' && w[1] == L'\\';
    const wchar_t *pre = unc ? L"\\\\?\\UNC\\" : L"\\\\?\\";
    const wchar_t *rest = unc ? w + 2 : w;
    size_t cap = wcslen(pre) + wcslen(rest) + 1;
    wchar_t *out = calloc(cap, sizeof(wchar_t));
    if (out) {
        wcscpy_s(out, cap, pre);
        wcscat_s(out, cap, rest);
    }
    free(w);
    return out;
}

// Win32 codes the Blood side words with error_text, mapped to the errno-ish
// constants in native.blood (ERROR_NOT_SAME_DEVICE 17 is EXDEV 18 there, and
// ops.blood branches on that value to fall back to copy+delete).
uint32_t blood_err(uint32_t e) {
    switch (e) {
        case 0: return 0;
        case ERROR_FILE_NOT_FOUND: case ERROR_PATH_NOT_FOUND: return 2;
        case ERROR_ACCESS_DENIED: return 13;
        case ERROR_SHARING_VIOLATION: case ERROR_LOCK_VIOLATION: return 16;
        case ERROR_ALREADY_EXISTS: case ERROR_FILE_EXISTS: return 17;
        case ERROR_NOT_SAME_DEVICE: return 18;
        case ERROR_INVALID_NAME: case ERROR_BAD_PATHNAME: return 22;
        case ERROR_HANDLE_DISK_FULL: case ERROR_DISK_FULL: return 28;
        case ERROR_FILENAME_EXCED_RANGE: return 36;
        case ERROR_DIR_NOT_EMPTY: return 39;
        case ERROR_CANCELLED: case ERROR_REQUEST_ABORTED: case ERROR_NO_ASSOCIATION: return e;
        // Out of the way of the errno values, which mean something else.
        default: return e < 100000 ? 100000 + e : e;
    }
}

// ---------------------------------------------------------------- waking the UI

void vein_wake(void) {
    if (g_host && InterlockedExchange(&g_wake_pending, 1) == 0)
        blood_ui_post_event(g_host, EV_HOTKEY, 0, WAKE_ID, 0);
}

void vein_wake_ack(void) { InterlockedExchange(&g_wake_pending, 0); }

// ---------------------------------------------------------------- listing

// Records: u8 flags (1 dir, 2 hidden, 4 link), u64 size, i64 unix ns, u32 name length, name.
uint64_t vein_list(const uint8_t *path, size_t n, uint32_t *err) {
    *err = 0;
    wchar_t *dir = widen_path(path, n);
    Blob *b = blob_new();
    if (!dir || !b) { free(dir); blob_drop(b); *err = blood_err(ERROR_INVALID_NAME); return 0; }
    size_t len = wcslen(dir), cap = len + 3;
    wchar_t *pat = calloc(cap, sizeof(wchar_t));
    if (!pat) { free(dir); blob_drop(b); *err = ERROR_OUTOFMEMORY; return 0; }
    wcscpy_s(pat, cap, dir);
    if (len && dir[len - 1] != L'\\') wcscat_s(pat, cap, L"\\");
    wcscat_s(pat, cap, L"*");
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileExW(pat, FindExInfoBasic, &fd, FindExSearchNameMatch, NULL, FIND_FIRST_EX_LARGE_FETCH);
    free(pat);
    if (h == INVALID_HANDLE_VALUE) {
        *err = blood_err(GetLastError());
        // A missing final component and an empty drive root look the same to
        // FindFirstFile; only an existing directory may answer as empty.
        if (*err == 2 && GetFileAttributesW(dir) != INVALID_FILE_ATTRIBUTES) {
            *err = 0;
            free(dir);
            return (uint64_t)(uintptr_t)b;
        }
        free(dir);
        blob_drop(b);
        return 0;
    }
    free(dir);
    do {
        if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
        char name[MAX_PATH * 4];
        int nn = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, fd.cFileName, -1, name, sizeof name, NULL, NULL);
        if (nn <= 1) continue; // unpaired surrogates cannot be represented, so the item is left alone
        uint8_t flags = 0;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) flags |= 1;
        if (fd.dwFileAttributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)) flags |= 2;
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) &&
            (fd.dwReserved0 == IO_REPARSE_TAG_SYMLINK || fd.dwReserved0 == IO_REPARSE_TAG_MOUNT_POINT)) flags |= 4;
        uint64_t size = ((uint64_t)fd.nFileSizeHigh << 32) | fd.nFileSizeLow;
        uint64_t ft = ((uint64_t)fd.ftLastWriteTime.dwHighDateTime << 32) | fd.ftLastWriteTime.dwLowDateTime;
        int64_t ns = ((int64_t)ft - 116444736000000000LL) * 100;
        uint32_t name_len = (uint32_t)(nn - 1);
        blob_put(b, &flags, 1);
        blob_put(b, &size, 8);
        blob_put(b, &ns, 8);
        blob_put(b, &name_len, 4);
        blob_put(b, name, name_len);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return (uint64_t)(uintptr_t)b;
}

// 0 missing, otherwise 1 | 2 dir | 4 link.
uint32_t vein_kind(const uint8_t *path, size_t n) {
    wchar_t *w = widen_path(path, n);
    if (!w) return 0;
    WIN32_FIND_DATAW fd;
    DWORD a = GetFileAttributesW(w);
    uint32_t out = 0;
    if (a != INVALID_FILE_ATTRIBUTES) {
        out = 1 | ((a & FILE_ATTRIBUTE_DIRECTORY) ? 2 : 0);
        if (a & FILE_ATTRIBUTE_REPARSE_POINT) {
            HANDLE h = FindFirstFileW(w, &fd);
            if (h != INVALID_HANDLE_VALUE) {
                if (fd.dwReserved0 == IO_REPARSE_TAG_SYMLINK || fd.dwReserved0 == IO_REPARSE_TAG_MOUNT_POINT) out |= 4;
                FindClose(h);
            }
        }
    }
    free(w);
    return out;
}

// name NUL path NUL, for each known folder that exists.
uint64_t vein_places(void) {
    static const struct { const wchar_t *name; const KNOWNFOLDERID *id; } P[] = {
        {L"Home", &FOLDERID_Profile},       {L"Desktop", &FOLDERID_Desktop}, {L"Downloads", &FOLDERID_Downloads},
        {L"Documents", &FOLDERID_Documents}, {L"Pictures", &FOLDERID_Pictures}, {L"Music", &FOLDERID_Music},
        {L"Videos", &FOLDERID_Videos},
    };
    Blob *b = blob_new();
    if (!b) return 0;
    for (size_t i = 0; i < sizeof P / sizeof P[0]; i++) {
        PWSTR w = NULL;
        if (SUCCEEDED(SHGetKnownFolderPath(P[i].id, 0, NULL, &w)) && w) {
            blob_put_wide(b, P[i].name);
            blob_put_wide(b, w);
        }
        CoTaskMemFree(w);
    }
    return (uint64_t)(uintptr_t)b;
}

// Records: u64 total, u64 free, path NUL, label NUL. Unready drives are left out.
uint64_t vein_drives(void) {
    Blob *b = blob_new();
    if (!b) return 0;
    DWORD old = 0;
    SetThreadErrorMode(SEM_FAILCRITICALERRORS, &old);
    DWORD mask = GetLogicalDrives();
    for (int i = 0; i < 26; i++) {
        if (!(mask & (1u << i))) continue;
        wchar_t root[] = {(wchar_t)(L'A' + i), L':', L'\\', 0};
        ULARGE_INTEGER avail = {0}, total = {0};
        if (!GetDiskFreeSpaceExW(root, &avail, &total, NULL)) continue;
        wchar_t label[MAX_PATH + 1] = {0};
        GetVolumeInformationW(root, label, MAX_PATH + 1, NULL, NULL, NULL, NULL, 0);
        uint64_t t = total.QuadPart, f = avail.QuadPart;
        char pathbuf[8];
        snprintf(pathbuf, sizeof pathbuf, "%c:\\", (char)('A' + i));
        blob_put(b, &t, 8);
        blob_put(b, &f, 8);
        blob_put(b, pathbuf, strlen(pathbuf) + 1);
        blob_put_wide(b, label);
    }
    SetThreadErrorMode(old, NULL);
    return (uint64_t)(uintptr_t)b;
}

// ---------------------------------------------------------------- file operations

static volatile LONG64 g_done;
static volatile LONG g_cancel;

void vein_progress_reset(void) {
    InterlockedExchange64(&g_done, 0);
    InterlockedExchange(&g_cancel, 0);
}
uint64_t vein_progress_done(void) { return (uint64_t)InterlockedCompareExchange64(&g_done, 0, 0); }
void vein_cancel(void) { InterlockedExchange(&g_cancel, 1); }
uint32_t vein_cancelled(void) { return (uint32_t)InterlockedCompareExchange(&g_cancel, 0, 0); }

typedef struct CopyState { uint64_t seen; ULONGLONG last_wake; } CopyState;

static DWORD CALLBACK copy_progress(LARGE_INTEGER total, LARGE_INTEGER moved, LARGE_INTEGER ss, LARGE_INTEGER sm,
                                    DWORD stream, DWORD reason, HANDLE src, HANDLE dst, LPVOID ctx) {
    (void)total; (void)ss; (void)sm; (void)stream; (void)reason; (void)src; (void)dst;
    CopyState *st = ctx;
    uint64_t now = (uint64_t)moved.QuadPart;
    if (now > st->seen) {
        InterlockedAdd64(&g_done, (LONG64)(now - st->seen));
        st->seen = now;
    }
    ULONGLONG t = GetTickCount64();
    if (t - st->last_wake > 80) { st->last_wake = t; vein_wake(); }
    return g_cancel ? PROGRESS_CANCEL : PROGRESS_CONTINUE;
}

// Never overwrites. A cancelled or failed copy leaves no partial file behind.
uint32_t vein_copy_file(const uint8_t *from, size_t fn, const uint8_t *to, size_t tn) {
    wchar_t *f = widen_path(from, fn), *t = widen_path(to, tn);
    uint32_t err = blood_err(ERROR_INVALID_NAME);
    if (f && t) {
        CopyState st = {0, GetTickCount64()};
        BOOL ok = CopyFileExW(f, t, copy_progress, &st, NULL, COPY_FILE_FAIL_IF_EXISTS | COPY_FILE_COPY_SYMLINK);
        err = ok ? 0 : blood_err(GetLastError());
    }
    free(f);
    free(t);
    return err;
}

// Same volume only and never overwrites: a different volume answers ERROR_NOT_SAME_DEVICE.
uint32_t vein_move(const uint8_t *from, size_t fn, const uint8_t *to, size_t tn) {
    wchar_t *f = widen_path(from, fn), *t = widen_path(to, tn);
    uint32_t err = blood_err(ERROR_INVALID_NAME);
    if (f && t) err = MoveFileExW(f, t, 0) ? 0 : blood_err(GetLastError());
    free(f);
    free(t);
    return err;
}

uint32_t vein_mkdir(const uint8_t *path, size_t n) {
    wchar_t *w = widen_path(path, n);
    uint32_t err = !w ? blood_err(ERROR_INVALID_NAME) : CreateDirectoryW(w, NULL) ? 0 : blood_err(GetLastError());
    free(w);
    return err;
}

// Removes one file or one empty directory. Used for the source side of a move between volumes.
uint32_t vein_remove(const uint8_t *path, size_t n) {
    wchar_t *w = widen_path(path, n);
    if (!w) return blood_err(ERROR_INVALID_NAME);
    DWORD a = GetFileAttributesW(w);
    if (a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_READONLY)) SetFileAttributesW(w, a & ~FILE_ATTRIBUTE_READONLY);
    BOOL ok = (a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY)) ? RemoveDirectoryW(w) : DeleteFileW(w);
    uint32_t err = ok ? 0 : blood_err(GetLastError());
    free(w);
    return err;
}

// Deletes a NUL separated list, to the Recycle Bin unless `permanent`. Windows itself asks first
// when an item is too big to recycle (FOF_WANTNUKEWARNING).
uint32_t vein_delete(const uint8_t *list, size_t n, uint32_t permanent) {
    HRESULT init = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    IFileOperation *op = NULL;
    HRESULT hr = CoCreateInstance(&CLSID_FileOperation, NULL, CLSCTX_ALL, &IID_IFileOperation, (void **)&op);
    if (SUCCEEDED(hr)) {
        DWORD flags = FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI | FOFX_EARLYFAILURE;
        if (!permanent) flags |= FOF_ALLOWUNDO | FOF_WANTNUKEWARNING | FOFX_RECYCLEONDELETE;
        hr = IFileOperation_SetOperationFlags(op, flags);
        if (g_hwnd) IFileOperation_SetOwnerWindow(op, g_hwnd);
        for (size_t i = 0; SUCCEEDED(hr) && i < n;) {
            size_t len = strnlen((const char *)list + i, n - i);
            wchar_t *w = widen(list + i, len);
            IShellItem *item = NULL;
            hr = w ? SHCreateItemFromParsingName(w, NULL, &IID_IShellItem, (void **)&item) : E_INVALIDARG;
            if (SUCCEEDED(hr)) hr = IFileOperation_DeleteItem(op, item, NULL);
            if (item) IShellItem_Release(item);
            free(w);
            i += len + 1;
        }
        if (SUCCEEDED(hr)) hr = IFileOperation_PerformOperations(op);
        BOOL aborted = FALSE;
        if (SUCCEEDED(hr) && SUCCEEDED(IFileOperation_GetAnyOperationsAborted(op, &aborted)) && aborted) hr = HRESULT_FROM_WIN32(ERROR_CANCELLED);
        IFileOperation_Release(op);
    }
    if (SUCCEEDED(init)) CoUninitialize();
    if (SUCCEEDED(hr)) return 0;
    return HRESULT_FACILITY(hr) == FACILITY_WIN32 ? blood_err((uint32_t)HRESULT_CODE(hr)) : (uint32_t)hr;
}

// Asks for one picture. Returns a blob with its path, or 0 when the user cancels.
uint64_t vein_pick_image(void) {
    HRESULT init = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    IFileOpenDialog *dlg = NULL;
    IShellItem *item = NULL;
    PWSTR w = NULL;
    Blob *b = NULL;
    static const COMDLG_FILTERSPEC kinds[] = {{L"Images", L"*.png;*.jpg;*.jpeg;*.gif;*.webp;*.bmp;*.svg"}};
    if (SUCCEEDED(CoCreateInstance(&CLSID_FileOpenDialog, NULL, CLSCTX_ALL, &IID_IFileOpenDialog, (void **)&dlg))) {
        IFileOpenDialog_SetTitle(dlg, L"Choose a background image");
        IFileOpenDialog_SetFileTypes(dlg, 1, kinds);
        DWORD opts = 0;
        if (SUCCEEDED(IFileOpenDialog_GetOptions(dlg, &opts))) IFileOpenDialog_SetOptions(dlg, opts | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST);
        if (SUCCEEDED(IFileOpenDialog_Show(dlg, g_hwnd)) && SUCCEEDED(IFileOpenDialog_GetResult(dlg, &item)) &&
            SUCCEEDED(IShellItem_GetDisplayName(item, SIGDN_FILESYSPATH, &w)) && (b = blob_new()))
            blob_put_wide(b, w);
        CoTaskMemFree(w);
        if (item) IShellItem_Release(item);
        IFileOpenDialog_Release(dlg);
    }
    if (SUCCEEDED(init)) CoUninitialize();
    return (uint64_t)(uintptr_t)b;
}

void vein_opacity(uint32_t percent) {
    if (g_hwnd) blood_win_set_window_opacity(g_hwnd, (float)percent / 100.0f);
}

// The Windows accent colour as 0xRRGGBB.
uint32_t vein_accent(void) {
    DWORD v = 0, size = sizeof v;
    // Stored as 0xAABBGGRR.
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\DWM", L"AccentColor", RRF_RT_REG_DWORD, NULL, &v, &size) == ERROR_SUCCESS)
        return (v & 0xFF) << 16 | (v & 0xFF00) | (v >> 16 & 0xFF);
    BOOL opaque = FALSE;
    return SUCCEEDED(DwmGetColorizationColor(&v, &opaque)) ? v & 0xFFFFFF : 0x0078D4;
}

// Colours the title bar to match the theme. Colours are 0xRRGGBB. Windows 10 ignores all but the first.
// With `see`, the title bar and the see-through parts of the window blur what is behind them.
void vein_caption(uint32_t light, uint32_t back, uint32_t text, uint32_t see) {
    if (!g_hwnd) return;
    BOOL dark = !light;
    COLORREF b = RGB(back >> 16 & 255, back >> 8 & 255, back & 255), t = RGB(text >> 16 & 255, text >> 8 & 255, text & 255);
    DwmSetWindowAttribute(g_hwnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof dark);
    int material = see ? 3 /* acrylic */ : 2 /* Mica, the toolkit's own */;
    DwmSetWindowAttribute(g_hwnd, 38 /* DWMWA_SYSTEMBACKDROP_TYPE */, &material, sizeof material);
    if (see) b = 0xFFFFFFFE; // DWMWA_COLOR_NONE
    DwmSetWindowAttribute(g_hwnd, 35 /* DWMWA_CAPTION_COLOR */, &b, sizeof b);
    DwmSetWindowAttribute(g_hwnd, 36 /* DWMWA_TEXT_COLOR */, &t, sizeof t);
}

// verb: 0 open, 1 open with, 2 properties.
uint32_t vein_open(const uint8_t *path, size_t n, uint32_t verb) {
    wchar_t *w = widen(path, n);
    if (!w) return blood_err(ERROR_INVALID_NAME);
    wchar_t *dir = _wcsdup(w);
    if (dir) PathRemoveFileSpecW(dir);
    SHELLEXECUTEINFOW si = {.cbSize = sizeof si};
    si.fMask = SEE_MASK_FLAG_NO_UI | (verb == 0 ? 0 : SEE_MASK_INVOKEIDLIST);
    si.hwnd = g_hwnd;
    si.lpVerb = verb == 1 ? L"openas" : verb == 2 ? L"properties" : NULL;
    si.lpFile = w;
    si.lpDirectory = verb == 0 ? dir : NULL;
    si.nShow = SW_SHOWNORMAL;
    uint32_t err = ShellExecuteExW(&si) ? 0 : blood_err(GetLastError());
    free(dir);
    free(w);
    return err;
}

// ---------------------------------------------------------------- clipboard and drag source

static IDataObject *data_object(const uint8_t *list, size_t n) {
    size_t count = 0, cap = 16;
    PIDLIST_ABSOLUTE *ids = malloc(cap * sizeof *ids);
    IDataObject *out = NULL;
    for (size_t i = 0; ids && i < n;) {
        size_t len = strnlen((const char *)list + i, n - i);
        wchar_t *w = widen(list + i, len);
        PIDLIST_ABSOLUTE id = w ? ILCreateFromPathW(w) : NULL;
        free(w);
        if (id) {
            if (count == cap) {
                PIDLIST_ABSOLUTE *grown = realloc(ids, cap * 2 * sizeof *ids);
                if (!grown) { ILFree(id); break; }
                ids = grown;
                cap *= 2;
            }
            ids[count++] = id;
        }
        i += len + 1;
    }
    IShellItemArray *arr = NULL;
    if (count && SUCCEEDED(SHCreateShellItemArrayFromIDLists((UINT)count, (PCIDLIST_ABSOLUTE_ARRAY)ids, &arr))) {
        IShellItemArray_BindToHandler(arr, NULL, &BHID_DataObject, &IID_IDataObject, (void **)&out);
        IShellItemArray_Release(arr);
    }
    for (size_t i = 0; i < count; i++) ILFree(ids[i]);
    free(ids);
    return out;
}

static CLIPFORMAT drop_effect_format(void) { return (CLIPFORMAT)RegisterClipboardFormatW(CFSTR_PREFERREDDROPEFFECT); }

uint32_t vein_clip_set(const uint8_t *list, size_t n, uint32_t cut) {
    IDataObject *d = data_object(list, n);
    if (!d) return 1;
    HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, sizeof(DWORD));
    if (g) {
        DWORD *p = GlobalLock(g);
        *p = cut ? DROPEFFECT_MOVE : (DROPEFFECT_COPY | DROPEFFECT_LINK);
        GlobalUnlock(g);
        FORMATETC f = {drop_effect_format(), NULL, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
        STGMEDIUM m = {.tymed = TYMED_HGLOBAL, .hGlobal = g};
        if (FAILED(IDataObject_SetData(d, &f, &m, TRUE))) GlobalFree(g);
    }
    HRESULT hr = OleSetClipboard(d);
    if (SUCCEEDED(hr)) hr = OleFlushClipboard();
    IDataObject_Release(d);
    return SUCCEEDED(hr) ? 0 : 1;
}

static void put_hdrop(Blob *b, HDROP drop) {
    UINT count = DragQueryFileW(drop, 0xFFFFFFFF, NULL, 0);
    for (UINT i = 0; i < count; i++) {
        UINT len = DragQueryFileW(drop, i, NULL, 0);
        wchar_t *w = calloc((size_t)len + 1, sizeof(wchar_t));
        if (w && DragQueryFileW(drop, i, w, len + 1)) blob_put_wide(b, w);
        free(w);
    }
}

// u8 cut, then the paths. 0 when the clipboard holds no files.
uint64_t vein_clip_get(void) {
    if (!IsClipboardFormatAvailable(CF_HDROP) || !OpenClipboard(g_hwnd)) return 0;
    Blob *b = blob_new();
    uint8_t cut = 0;
    HANDLE fx = GetClipboardData(drop_effect_format());
    DWORD *p = fx ? GlobalLock(fx) : NULL;
    if (p) {
        cut = (*p & DROPEFFECT_MOVE) ? 1 : 0;
        GlobalUnlock(fx);
    }
    HANDLE h = GetClipboardData(CF_HDROP);
    if (b) blob_put(b, &cut, 1);
    if (b && h) put_hdrop(b, (HDROP)h);
    CloseClipboard();
    return (uint64_t)(uintptr_t)b;
}

void vein_clip_clear(void) { OleSetClipboard(NULL); }

// Runs the modal OLE drag. The pointer must already be down on the UI thread's window. Answers 0
// when the files were dropped or the drag was cancelled, else the error.
uint32_t vein_drag_out(const uint8_t *list, size_t n) {
    // OLE counts these calls per thread, so asking again is harmless and covers a failed start.
    HRESULT init = OleInitialize(NULL);
    if (FAILED(init)) return (uint32_t)init;
    HRESULT hr = E_FAIL;
    IDataObject *d = data_object(list, n);
    if (d) {
        ReleaseCapture();
        DWORD effect = 0;
        hr = SHDoDragDrop(g_hwnd, d, NULL, DROPEFFECT_COPY | DROPEFFECT_MOVE | DROPEFFECT_LINK, &effect);
        IDataObject_Release(d);
        // The drag swallowed the button release, so hand the window one it can match to its press.
        if (g_hwnd) PostMessageW(g_hwnd, WM_LBUTTONUP, 0, MAKELPARAM(-1, -1));
    }
    OleUninitialize();
    return SUCCEEDED(hr) ? 0 : (uint32_t)hr;
}

static bool held(int key) { return (GetAsyncKeyState(key) & 0x8000) != 0; }

// Whether a drag is leaving this window: 0 no, 1 yes, 2 the button was let go somewhere else.
// Alt and the Windows key count as leaving, because once another window is in front Windows no
// longer lets this one start a drag.
uint32_t vein_drag_leaving(void) {
    POINT p;
    if (!g_hwnd || !GetCursorPos(&p)) return 0;
    HWND w = WindowFromPoint(p);
    // Another program's window counts even where it overlaps ours.
    bool outside = !w || GetAncestor(w, GA_ROOT) != GetAncestor(g_hwnd, GA_ROOT);
    bool switching = held(VK_MENU) || held(VK_LWIN) || held(VK_RWIN);
    if (!outside && !switching) return 0;
    return held(GetSystemMetrics(SM_SWAPBUTTON) ? VK_RBUTTON : VK_LBUTTON) ? 1 : outside ? 2 : 0;
}

// ---------------------------------------------------------------- drop target

// phase: 0 nothing new, 1 hovering, 2 left, 3 dropped. effect: 0 let the app choose, 1 copy, 2 move.
typedef struct DropState { int32_t phase, x, y, effect; } DropState;
static DropState g_drop;
static Blob *g_drop_paths;
static volatile LONG g_drop_ok = 1;
static bool g_drop_files;

static HRESULT STDMETHODCALLTYPE dt_qi(IDropTarget *t, REFIID id, void **out) {
    if (IsEqualIID(id, &IID_IUnknown) || IsEqualIID(id, &IID_IDropTarget)) { *out = t; return S_OK; }
    *out = NULL;
    return E_NOINTERFACE;
}
static ULONG STDMETHODCALLTYPE dt_ref(IDropTarget *t) { (void)t; return 1; }

static void drop_at(POINTL pt, DWORD keys, int32_t phase) {
    POINT p = {pt.x, pt.y};
    ScreenToClient(g_hwnd, &p);
    double scale = (double)GetDpiForWindow(g_hwnd) / 96.0;
    g_drop.x = (int32_t)(p.x / scale);
    g_drop.y = (int32_t)(p.y / scale);
    g_drop.effect = (keys & MK_CONTROL) ? 1 : (keys & MK_SHIFT) ? 2 : 0;
    g_drop.phase = phase;
    vein_wake();
}

static DWORD drop_cursor(DWORD keys, DWORD allowed) {
    if (!g_drop_files || !g_drop_ok) return DROPEFFECT_NONE;
    if ((keys & MK_SHIFT) && (allowed & DROPEFFECT_MOVE)) return DROPEFFECT_MOVE;
    if (allowed & DROPEFFECT_COPY) return DROPEFFECT_COPY;
    return allowed & DROPEFFECT_MOVE;
}

static HRESULT STDMETHODCALLTYPE dt_enter(IDropTarget *t, IDataObject *d, DWORD keys, POINTL pt, DWORD *fx) {
    (void)t;
    FORMATETC f = {CF_HDROP, NULL, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
    g_drop_files = IDataObject_QueryGetData(d, &f) == S_OK;
    if (g_drop_files) drop_at(pt, keys, 1);
    *fx = drop_cursor(keys, *fx);
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE dt_over(IDropTarget *t, DWORD keys, POINTL pt, DWORD *fx) {
    (void)t;
    if (g_drop_files) drop_at(pt, keys, 1);
    *fx = drop_cursor(keys, *fx);
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE dt_leave(IDropTarget *t) {
    (void)t;
    if (g_drop_files) { g_drop.phase = 2; vein_wake(); }
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE dt_drop(IDropTarget *t, IDataObject *d, DWORD keys, POINTL pt, DWORD *fx) {
    (void)t;
    FORMATETC f = {CF_HDROP, NULL, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
    STGMEDIUM m = {0};
    if (g_drop_files && IDataObject_GetData(d, &f, &m) == S_OK) {
        Blob *b = blob_new();
        if (b) put_hdrop(b, (HDROP)m.hGlobal);
        ReleaseStgMedium(&m);
        blob_drop(g_drop_paths);
        g_drop_paths = b;
        drop_at(pt, keys, 3);
    }
    // Always NONE: VeinExplorer carries out moves itself, and answering MOVE would tell the
    // source program to delete the originals as well.
    *fx = DROPEFFECT_NONE;
    return S_OK;
}

static IDropTargetVtbl g_drop_vtbl = {dt_qi, dt_ref, dt_ref, dt_enter, dt_over, dt_leave, dt_drop};
static IDropTarget g_drop_target = {&g_drop_vtbl};

// Reads and clears the latest drop state as {phase, x, y, effect}.
void vein_drop_poll(int32_t *out, size_t n) {
    if (n < 4) return;
    out[0] = g_drop.phase;
    out[1] = g_drop.x;
    out[2] = g_drop.y;
    out[3] = g_drop.effect;
    g_drop.phase = 0;
}
uint64_t vein_drop_take(void) {
    Blob *b = g_drop_paths;
    g_drop_paths = NULL;
    return (uint64_t)(uintptr_t)b;
}
void vein_drop_allow(uint32_t ok) { InterlockedExchange(&g_drop_ok, ok ? 1 : 0); }

// ---------------------------------------------------------------- folder watching

static HANDLE g_watch_thread, g_watch_ctl;
static SRWLOCK g_watch_lock = SRWLOCK_INIT;
static wchar_t *g_watch_path[WATCH_SLOTS];
static bool g_watch_new[WATCH_SLOTS];
static bool g_watch_quit;
static volatile LONG g_watch_hits;

static DWORD WINAPI watch_main(LPVOID arg) {
    (void)arg;
    HANDLE dirs[WATCH_SLOTS] = {INVALID_HANDLE_VALUE, INVALID_HANDLE_VALUE};
    for (;;) {
        HANDLE waits[WATCH_SLOTS + 1] = {g_watch_ctl};
        int slot_of[WATCH_SLOTS + 1] = {-1};
        DWORD n = 1;
        for (int i = 0; i < WATCH_SLOTS; i++)
            if (dirs[i] != INVALID_HANDLE_VALUE) { slot_of[n] = i; waits[n++] = dirs[i]; }
        DWORD r = WaitForMultipleObjects(n, waits, FALSE, INFINITE);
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
            Sleep(150); // let a burst of changes settle into one refresh
            if (!FindNextChangeNotification(dirs[slot])) {
                FindCloseChangeNotification(dirs[slot]);
                dirs[slot] = INVALID_HANDLE_VALUE;
            }
            InterlockedOr(&g_watch_hits, 1L << slot);
            vein_wake();
        } else {
            return 1;
        }
    }
}

// An empty path stops watching that slot.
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

// The working directory as a blob (path plus its NUL), empty on failure.
uint64_t vein_cwd(void) {
    wchar_t buf[MAX_PATH];
    Blob *b = blob_new();
    if (b && GetCurrentDirectoryW(MAX_PATH, buf)) blob_put_wide(b, buf);
    return (uint64_t)(uintptr_t)b;
}

// ---------------------------------------------------------------- one window for folders sent by the taskbar

#define INBOX_CLASS L"VeinExplorerInbox"
#define INBOX_MAGIC 0x5645494Eu

// Paths other launches handed over, NUL separated. Only touched on the window's thread.
static Blob g_inbox;
static HWND g_inbox_hwnd;

static LRESULT CALLBACK inbox_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg != WM_COPYDATA) return DefWindowProcW(h, msg, wp, lp);
    const COPYDATASTRUCT *d = (const COPYDATASTRUCT *)lp;
    if (d->dwData != INBOX_MAGIC || !d->cbData || d->cbData > 128 * 1024 || d->cbData % sizeof(wchar_t)) return 0;
    const wchar_t *w = d->lpData;
    if (w[d->cbData / sizeof(wchar_t) - 1] != 0 || !blob_put_wide(&g_inbox, w)) return 0;
    if (g_hwnd) {
        if (IsIconic(g_hwnd)) ShowWindow(g_hwnd, SW_RESTORE);
        SetForegroundWindow(g_hwnd);
    }
    vein_wake();
    return 1;
}

static HWND inbox_find(void) { return FindWindowExW(HWND_MESSAGE, NULL, INBOX_CLASS, NULL); }

uint32_t vein_running(void) { return inbox_find() != NULL; }

// Gives a folder to the window that is already open. Returns 0 when there is none to take it.
uint32_t vein_hand_over(const uint8_t *path, size_t n) {
    HWND to = inbox_find();
    wchar_t *w = to ? widen(path, n) : NULL;
    if (!w) return 0;
    // Relative paths only mean something in this process.
    DWORD cap = GetFullPathNameW(w, 0, NULL, NULL);
    wchar_t *full = cap ? calloc(cap, sizeof(wchar_t)) : NULL;
    DWORD_PTR took = 0;
    if (full && GetFullPathNameW(w, cap, full, NULL)) {
        DWORD pid = 0;
        GetWindowThreadProcessId(to, &pid);
        AllowSetForegroundWindow(pid);
        COPYDATASTRUCT d = {INBOX_MAGIC, (DWORD)((wcslen(full) + 1) * sizeof(wchar_t)), full};
        if (!SendMessageTimeoutW(to, WM_COPYDATA, 0, (LPARAM)&d, SMTO_ABORTIFHUNG, 3000, &took)) took = 0;
    }
    free(full);
    free(w);
    return took == 1;
}

uint64_t vein_inbox_take(void) {
    if (!g_inbox.len) return 0;
    Blob *b = blob_new();
    if (!b) return 0;
    *b = g_inbox;
    memset(&g_inbox, 0, sizeof g_inbox);
    return (uint64_t)(uintptr_t)b;
}

// ---------------------------------------------------------------- the taskbar's right-click menu

static const PROPERTYKEY k_title = {{0xF29F85E0, 0x4FF9, 0x1068, {0xAB, 0x91, 0x08, 0x00, 0x2B, 0x27, 0xB3, 0xD9}}, 2};

// A menu entry that starts this program, with `args` already quoted.
static IShellLinkW *jump_link(wchar_t *title, const wchar_t *args, const wchar_t *tip) {
    wchar_t exe[MAX_PATH];
    DWORD len = GetModuleFileNameW(NULL, exe, MAX_PATH);
    if (!len || len == MAX_PATH) return NULL;
    IShellLinkW *l = NULL;
    if (FAILED(CoCreateInstance(&CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, &IID_IShellLinkW, (void **)&l))) return NULL;
    IPropertyStore *ps = NULL;
    PROPVARIANT v = {.vt = VT_LPWSTR, .pwszVal = title};
    bool ok = SUCCEEDED(IShellLinkW_SetPath(l, exe)) && SUCCEEDED(IShellLinkW_SetArguments(l, args)) &&
              SUCCEEDED(IShellLinkW_SetIconLocation(l, exe, 0)) &&
              SUCCEEDED(IShellLinkW_QueryInterface(l, &IID_IPropertyStore, (void **)&ps)) &&
              SUCCEEDED(IPropertyStore_SetValue(ps, &k_title, &v)) && SUCCEEDED(IPropertyStore_Commit(ps));
    if (wcslen(tip) < INFOTIPSIZE) IShellLinkW_SetDescription(l, tip);
    if (ps) IPropertyStore_Release(ps);
    if (ok) return l;
    IShellLinkW_Release(l);
    return NULL;
}

static bool jump_removed(IObjectArray *gone, const wchar_t *args) {
    UINT n = 0;
    if (gone) IObjectArray_GetCount(gone, &n);
    for (UINT i = 0; i < n; i++) {
        IShellLinkW *l = NULL;
        wchar_t have[2048] = L"";
        if (FAILED(IObjectArray_GetAt(gone, i, &IID_IShellLinkW, (void **)&l))) continue;
        IShellLinkW_GetArguments(l, have, 2048);
        IShellLinkW_Release(l);
        if (_wcsicmp(have, args) == 0) return true;
    }
    return false;
}

// Adds a group from title NUL path NUL pairs. Windows refuses a group holding anything the user removed.
static void jump_group(ICustomDestinationList *list, IObjectArray *gone, const wchar_t *name, const uint8_t *pairs, size_t n) {
    IObjectCollection *c = NULL;
    if (FAILED(CoCreateInstance(&CLSID_EnumerableObjectCollection, NULL, CLSCTX_INPROC_SERVER, &IID_IObjectCollection, (void **)&c))) return;
    UINT added = 0;
    for (size_t at = 0; at < n;) {
        size_t tn = strnlen((const char *)pairs + at, n - at);
        size_t p = at + tn + 1;
        if (p >= n) break;
        size_t pn = strnlen((const char *)pairs + p, n - p);
        wchar_t *title = widen(pairs + at, tn), *path = widen(pairs + p, pn);
        at = p + pn + 1;
        size_t len = path ? wcslen(path) : 0;
        wchar_t *args = calloc(len + 4, sizeof(wchar_t));
        if (title && len && args) {
            // A backslash before the closing quote would escape it, as in "C:\".
            swprintf_s(args, len + 4, L"\"%ls%ls\"", path, path[len - 1] == L'\\' ? L"\\" : L"");
            IShellLinkW *l = jump_removed(gone, args) ? NULL : jump_link(title, args, path);
            if (l) {
                if (SUCCEEDED(IObjectCollection_AddObject(c, (IUnknown *)l))) added++;
                IShellLinkW_Release(l);
            }
        }
        free(args);
        free(title);
        free(path);
    }
    IObjectArray *arr = NULL;
    // This also fails, harmlessly, when the user told Windows not to show recent items.
    if (added && SUCCEEDED(IObjectCollection_QueryInterface(c, &IID_IObjectArray, (void **)&arr))) {
        ICustomDestinationList_AppendCategory(list, name, arr);
        IObjectArray_Release(arr);
    }
    IObjectCollection_Release(c);
}

// Rebuilds the menu. Returns a blob with the arguments of entries the user took off it, or 0.
uint64_t vein_jump(const uint8_t *favs, size_t fn, const uint8_t *recent, size_t rn) {
    HRESULT init = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    ICustomDestinationList *list = NULL;
    IObjectArray *gone = NULL;
    Blob *b = NULL;
    UINT slots = 0;
    if (SUCCEEDED(CoCreateInstance(&CLSID_DestinationList, NULL, CLSCTX_INPROC_SERVER, &IID_ICustomDestinationList, (void **)&list)) &&
        SUCCEEDED(ICustomDestinationList_BeginList(list, &slots, &IID_IObjectArray, (void **)&gone))) {
        jump_group(list, gone, L"Favourites", favs, fn);
        jump_group(list, gone, L"Recent", recent, rn);
        IObjectCollection *tasks = NULL;
        if (SUCCEEDED(CoCreateInstance(&CLSID_EnumerableObjectCollection, NULL, CLSCTX_INPROC_SERVER, &IID_IObjectCollection, (void **)&tasks))) {
            wchar_t title[] = L"New window";
            IShellLinkW *l = jump_link(title, L"", L"Open another VeinExplorer window");
            IObjectArray *arr = NULL;
            if (l && SUCCEEDED(IObjectCollection_AddObject(tasks, (IUnknown *)l)) &&
                SUCCEEDED(IObjectCollection_QueryInterface(tasks, &IID_IObjectArray, (void **)&arr))) {
                ICustomDestinationList_AddUserTasks(list, arr);
                IObjectArray_Release(arr);
            }
            if (l) IShellLinkW_Release(l);
            IObjectCollection_Release(tasks);
        }
        UINT n = 0;
        if (SUCCEEDED(ICustomDestinationList_CommitList(list)) && gone) IObjectArray_GetCount(gone, &n);
        if (n) b = blob_new();
        for (UINT i = 0; b && i < n; i++) {
            IShellLinkW *l = NULL;
            wchar_t args[2048] = L"";
            if (FAILED(IObjectArray_GetAt(gone, i, &IID_IShellLinkW, (void **)&l))) continue;
            if (SUCCEEDED(IShellLinkW_GetArguments(l, args, 2048)) && args[0]) blob_put_wide(b, args);
            IShellLinkW_Release(l);
        }
    }
    if (gone) IObjectArray_Release(gone);
    if (list) ICustomDestinationList_Release(list);
    if (SUCCEEDED(init)) CoUninitialize();
    return (uint64_t)(uintptr_t)b;
}

// ---------------------------------------------------------------- lifetime

uint32_t vein_start(uint64_t host) {
    g_host = host;
    g_hwnd = (HWND)ui_win_hwnd_for_host(host);
    g_watch_ctl = CreateEventW(NULL, FALSE, FALSE, NULL);
    g_watch_thread = CreateThread(NULL, 0, watch_main, NULL, 0, NULL);
    // Made only now, because a window made earlier would fix the scaling mode before the toolkit sets it.
    // A picker is only open for a moment, so folders are never sent to it.
    if (!g_picking && !inbox_find()) {
        WNDCLASSW wc = {.lpfnWndProc = inbox_proc, .hInstance = GetModuleHandleW(NULL), .lpszClassName = INBOX_CLASS};
        RegisterClassW(&wc);
        g_inbox_hwnd = CreateWindowExW(0, INBOX_CLASS, NULL, 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, wc.hInstance, NULL);
    }
    if (!g_hwnd) return 1;
    if (FAILED(OleInitialize(NULL))) return 2;
    return SUCCEEDED(RegisterDragDrop(g_hwnd, &g_drop_target)) ? 0 : 3;
}

void vein_stop(void) {
    if (g_inbox_hwnd) DestroyWindow(g_inbox_hwnd);
    g_inbox_hwnd = NULL;
    if (g_hwnd) RevokeDragDrop(g_hwnd);
    g_host = 0;
    AcquireSRWLockExclusive(&g_watch_lock);
    g_watch_quit = true;
    ReleaseSRWLockExclusive(&g_watch_lock);
    if (g_watch_ctl) SetEvent(g_watch_ctl);
    if (g_watch_thread) WaitForSingleObject(g_watch_thread, 1000);
}
