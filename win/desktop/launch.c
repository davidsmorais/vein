// Starts other programs in a folder, and creates files.
#include "../core/vein_win.h"
#include <shellapi.h>
#include <shlobj.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t run(const wchar_t *program, const wchar_t *args, const wchar_t *dir) {
    SHELLEXECUTEINFOW si = {.cbSize = sizeof si, .fMask = SEE_MASK_FLAG_NO_UI | SEE_MASK_NOASYNC};
    si.lpFile = program;
    si.lpParameters = args;
    si.lpDirectory = dir;
    si.nShow = SW_SHOWNORMAL;
    return ShellExecuteExW(&si) ? 0 : blood_err(GetLastError());
}

// Windows Terminal when it is installed, and PowerShell when it is not.
uint32_t vein_terminal(const uint8_t *dir, size_t n) {
    wchar_t *w = widen(dir, n);
    if (!w) return blood_err(ERROR_INVALID_NAME);
    size_t len = wcslen(w), cap = len + 16;
    wchar_t *args = malloc(cap * sizeof *args);
    uint32_t err = blood_err(ERROR_NOT_ENOUGH_MEMORY);
    if (args) {
        // A backslash before the closing quote would escape the quote.
        swprintf(args, cap, L"-d \"%ls%ls\"", w, len && w[len - 1] == L'\\' ? L"\\" : L"");
        err = run(L"wt.exe", args, w);
        if (err) err = run(L"powershell.exe", L"-NoExit", w);
    }
    free(args);
    free(w);
    return err;
}

// Opens a folder. For other items, opens the folder that contains the item and selects the item.
uint32_t vein_explorer(const uint8_t *path, size_t n) {
    wchar_t *w = widen(path, n);
    if (!w) return blood_err(ERROR_INVALID_NAME);
    DWORD attrs = GetFileAttributesW(w);
    uint32_t err = attrs == INVALID_FILE_ATTRIBUTES ? blood_err(GetLastError()) : 0;
    size_t cap = wcslen(w) + 16;
    wchar_t *args = err ? NULL : malloc(cap * sizeof *args);
    if (args) {
        swprintf(args, cap, attrs & FILE_ATTRIBUTE_DIRECTORY ? L"\"%ls\"" : L"/select,\"%ls\"", w);
        err = run(L"explorer.exe", args, NULL);
    }
    free(args);
    free(w);
    return err;
}

// Creates an empty file, and never overwrites a file.
uint32_t vein_new_file(const uint8_t *path, size_t n) {
    wchar_t *w = widen_path(path, n);
    if (!w) return blood_err(ERROR_INVALID_NAME);
    HANDLE h = CreateFileW(w, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    uint32_t err = h == INVALID_HANDLE_VALUE ? blood_err(GetLastError()) : 0;
    if (!err) CloseHandle(h);
    free(w);
    return err;
}
