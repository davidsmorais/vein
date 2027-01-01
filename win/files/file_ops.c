// Moves, creates and removes single items, and does the deletes that only Windows can do.
#include "../core/vein_win.h"
#include <ole2.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Moves in the same volume only, and never overwrites. For a different volume, returns ERROR_NOT_SAME_DEVICE.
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

// Removes one file or one empty directory. A move between volumes uses it for the source.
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

// Deletes a list of paths with a NUL between them. The items go to the Recycle Bin unless
// `permanent` is set. Windows itself asks first when an item is too large for the Recycle Bin
// (FOF_WANTNUKEWARNING).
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

