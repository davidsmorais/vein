// Gives files to other programs, and lets the user select a picture.
#include "../core/vein_win.h"
#include <ole2.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Asks the user for one picture. `words` contains the title and the name of the pictures in the list. Returns a blob with the path of the picture, or 0 when the user cancels.
uint64_t vein_pick_image(const uint8_t *words, size_t n) {
    wchar_t name[2][80];
    widen_words(words, n, name, 2);
    HRESULT init = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    IFileOpenDialog *dlg = NULL;
    IShellItem *item = NULL;
    PWSTR w = NULL;
    Blob *b = NULL;
    const COMDLG_FILTERSPEC kinds[] = {{name[1], L"*.png;*.jpg;*.jpeg;*.gif;*.webp;*.bmp;*.svg;*.qoi;*.ppm;*.tga;*.tif;*.tiff"}};
    if (SUCCEEDED(CoCreateInstance(&CLSID_FileOpenDialog, NULL, CLSCTX_ALL, &IID_IFileOpenDialog, (void **)&dlg))) {
        IFileOpenDialog_SetTitle(dlg, name[0]);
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

// verb: 0 open, 1 open with, 2 properties. To open a file can take time and shows no window, so a worker
// calls it. The other two show windows that belong to the thread that calls.
uint32_t vein_open(const uint8_t *path, size_t n, uint32_t verb) {
    wchar_t *w = widen(path, n);
    if (!w) return blood_err(ERROR_INVALID_NAME);
    wchar_t *dir = _wcsdup(w);
    if (dir) PathRemoveFileSpecW(dir);
    SHELLEXECUTEINFOW si = {.cbSize = sizeof si};
    si.fMask = SEE_MASK_FLAG_NO_UI | (verb == 0 ? SEE_MASK_NOASYNC : SEE_MASK_INVOKEIDLIST);
    si.hwnd = g_hwnd;
    si.lpVerb = verb == 1 ? L"openas" : verb == 2 ? L"properties" : NULL;
    si.lpFile = w;
    si.lpDirectory = verb == 0 ? dir : NULL;
    si.nShow = SW_SHOWNORMAL;
    HRESULT init = verb == 0 ? CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE) : E_FAIL;
    uint32_t err = ShellExecuteExW(&si) ? 0 : blood_err(GetLastError());
    if (SUCCEEDED(init)) CoUninitialize();
    free(dir);
    free(w);
    return err;
}

