// Makes VeinExplorer the program that Windows uses for folders and for Open and Save dialogs, and reverses
// that change.
//
// Changes only the registry of the current user. The code keeps the previous values under `Before`. Thus,
// when the user sets a switch to off, the previous program opens folders again.
#include "../core/vein_win.h"
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SETTINGS L"Software\\VeinExplorer"
#define BEFORE SETTINGS L"\\Before"
#define CLASSES L"Software\\Classes\\"
#define DIALOG L"{DC1C5A9C-E88A-4DDE-A5A1-60F82A20AEF7}" // the Open dialog
#define SAVE L"{C0B4E2F3-BA21-4773-8DBA-335EC946EB8B}"   // the Save dialog
#define WIN_E L"{52205FD8-5DFB-447D-801A-D0B52F2E83E1}"  // the item that Win+E opens

enum { FOLDERS = 1, DIALOGS = 2, BUILT_IN = 4, CLI_ON = 8, WIN_E_KEY = 16 };
// The type of a value: fixed text, this program with or without a folder, or a dialog DLL.
typedef enum { TEXT, OPEN, START, DLL64, DLL32 } Holds;

// `owner` is the entry that tells if the full group still belongs to VeinExplorer.
typedef struct Entry { uint32_t which; int owner; const wchar_t *key, *name; Holds holds; const wchar_t *text; } Entry;

static const Entry k_entries[] = {
    {FOLDERS, 0, L"Directory\\shell\\open\\command", NULL, OPEN, NULL},
    {FOLDERS, 0, L"Directory\\shell\\open\\command", L"DelegateExecute", TEXT, L""},
    {FOLDERS, 0, L"Directory\\shell", NULL, TEXT, L"open"},
    {FOLDERS, 3, L"Directory\\shell\\explore\\command", NULL, OPEN, NULL},
    {FOLDERS, 3, L"Directory\\shell\\explore\\command", L"DelegateExecute", TEXT, L""},
    {FOLDERS, 5, L"Drive\\shell\\open\\command", NULL, OPEN, NULL},
    {FOLDERS, 5, L"Drive\\shell\\open\\command", L"DelegateExecute", TEXT, L""},
    {FOLDERS, 5, L"Drive\\shell", NULL, TEXT, L"open"},
    {FOLDERS, 8, L"Drive\\shell\\explore\\command", NULL, OPEN, NULL},
    {FOLDERS, 8, L"Drive\\shell\\explore\\command", L"DelegateExecute", TEXT, L""},
    {WIN_E_KEY, 10, L"CLSID\\" WIN_E L"\\shell\\opennewwindow\\command", NULL, START, NULL},
    {WIN_E_KEY, 10, L"CLSID\\" WIN_E L"\\shell\\opennewwindow\\command", L"DelegateExecute", TEXT, L""},
    // This entry is last, so that a program never finds an incomplete class.
    {DIALOGS, 13, L"CLSID\\" DIALOG L"\\InprocServer32", L"ThreadingModel", TEXT, L"Apartment"},
    {DIALOGS, 13, L"CLSID\\" DIALOG L"\\InprocServer32", NULL, DLL64, NULL},
    {DIALOGS, 15, L"WOW6432Node\\CLSID\\" DIALOG L"\\InprocServer32", L"ThreadingModel", TEXT, L"Apartment"},
    {DIALOGS, 15, L"WOW6432Node\\CLSID\\" DIALOG L"\\InprocServer32", NULL, DLL32, NULL},
    // "Show in folder" in browsers and other programs asks for `Folder`, not `Directory`.
    // `Folder` also includes places that are not on disk, and `vein_elsewhere` gives those to
    // Windows.
    {FOLDERS, 16, L"Folder\\shell\\open\\command", NULL, OPEN, NULL},
    {FOLDERS, 16, L"Folder\\shell\\open\\command", L"DelegateExecute", TEXT, L""},
    {FOLDERS, 18, L"Folder\\shell\\explore\\command", NULL, OPEN, NULL},
    {FOLDERS, 18, L"Folder\\shell\\explore\\command", L"DelegateExecute", TEXT, L""},
    {FOLDERS, 20, L"Folder\\shell\\opennewwindow\\command", NULL, OPEN, NULL},
    {FOLDERS, 20, L"Folder\\shell\\opennewwindow\\command", L"DelegateExecute", TEXT, L""},
    {DIALOGS, 23, L"CLSID\\" SAVE L"\\InprocServer32", L"ThreadingModel", TEXT, L"Apartment"},
    {DIALOGS, 23, L"CLSID\\" SAVE L"\\InprocServer32", NULL, DLL64, NULL},
    {DIALOGS, 25, L"WOW6432Node\\CLSID\\" SAVE L"\\InprocServer32", L"ThreadingModel", TEXT, L"Apartment"},
    {DIALOGS, 25, L"WOW6432Node\\CLSID\\" SAVE L"\\InprocServer32", NULL, DLL32, NULL},
};
#define ENTRIES (sizeof k_entries / sizeof k_entries[0])

static wchar_t *read_text(const wchar_t *key, const wchar_t *name) {
    DWORD size = 0;
    if (RegGetValueW(HKEY_CURRENT_USER, key, name, RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND, NULL, NULL, &size) != ERROR_SUCCESS) return NULL;
    wchar_t *w = calloc(size / sizeof(wchar_t) + 1, sizeof(wchar_t));
    if (w && RegGetValueW(HKEY_CURRENT_USER, key, name, RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND, NULL, w, &size) != ERROR_SUCCESS) { free(w); w = NULL; }
    return w;
}

static LSTATUS write_text(const wchar_t *key, const wchar_t *name, const wchar_t *w) {
    return RegSetKeyValueW(HKEY_CURRENT_USER, key, name, REG_SZ, w, (DWORD)((wcslen(w) + 1) * sizeof(wchar_t)));
}

static const wchar_t *own_exe(void) {
    static wchar_t path[MAX_PATH];
    if (!path[0]) {
        DWORD n = GetModuleFileNameW(NULL, path, MAX_PATH);
        if (n >= MAX_PATH) path[0] = 0;
    }
    return path;
}

// ---------------------------------------------------------------- the DLLs inside this program

static const void *resource(const wchar_t *name, DWORD *size) {
    HRSRC r = FindResourceW(NULL, name, (LPCWSTR)RT_RCDATA);
    HGLOBAL g = r ? LoadResource(NULL, r) : NULL;
    *size = r ? SizeofResource(NULL, r) : 0;
    return g ? LockResource(g) : NULL;
}

// The path of a DLL. The name of the folder comes from its contents. Thus, a new version never
// replaces a file that a program uses.
static bool dll_path(Holds which, wchar_t *out, size_t cap, bool write) {
    DWORD size = 0;
    const uint8_t *p = resource(which == DLL64 ? L"DIALOG64" : L"DIALOG32", &size);
    PWSTR base = NULL;
    if (!p || FAILED(SHGetKnownFolderPath(&FOLDERID_LocalAppData, 0, NULL, &base))) return false;
    uint64_t hash = 14695981039346656037ull;
    for (DWORD i = 0; i < size; i++) hash = (hash ^ p[i]) * 1099511628211ull;
    int n = swprintf_s(out, cap, L"%ls\\VeinExplorer\\dialog\\%016llx", base, (unsigned long long)hash);
    CoTaskMemFree(base);
    if (n < 0) return false;
    if (write) SHCreateDirectoryExW(NULL, out, NULL);
    wcscat_s(out, cap, L"\\vein_dialog.dll");
    if (!write) return true;
    WIN32_FILE_ATTRIBUTE_DATA have;
    if (GetFileAttributesExW(out, GetFileExInfoStandard, &have) && have.nFileSizeLow == size) return true;
    HANDLE f = CreateFileW(out, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return false;
    DWORD wrote = 0;
    bool ok = WriteFile(f, p, size, &wrote, NULL) && wrote == size;
    CloseHandle(f);
    if (!ok) DeleteFileW(out);
    return ok;
}

// ---------------------------------------------------------------- one value

static bool value_for(const Entry *e, const wchar_t *exe, wchar_t *out, size_t cap, bool write) {
    switch (e->holds) {
    case TEXT: return wcscpy_s(out, cap, e->text) == 0;
    case OPEN: return swprintf_s(out, cap, L"\"%ls\" \"%%1\"", exe) > 0;
    case START: return swprintf_s(out, cap, L"\"%ls\"", exe) > 0;
    default: return dll_path(e->holds, out, cap, write);
    }
}

static void class_key(const Entry *e, wchar_t *out, size_t cap) { swprintf_s(out, cap, CLASSES L"%ls", e->key); }
static void before_name(const Entry *e, wchar_t *out, size_t cap) { swprintf_s(out, cap, L"%ls|%ls", e->key, e->name ? e->name : L""); }

// True if VeinExplorer wrote this value for the program at `exe`.
static bool is_ours(const Entry *e, const wchar_t *exe) {
    wchar_t key[512], want[MAX_PATH * 2];
    class_key(e, key, 512);
    wchar_t *have = read_text(key, e->name);
    bool ours = false;
    // All versions of the DLL count, because an update changes the folder of the DLL.
    if (have && (e->holds == DLL64 || e->holds == DLL32)) ours = StrStrIW(have, L"\\VeinExplorer\\dialog\\") != NULL;
    else if (have && exe && value_for(e, exe, want, MAX_PATH * 2, false)) ours = !_wcsicmp(have, want);
    free(have);
    return ours;
}

// Records the current value, or records that there is none.
static LSTATUS remember(const Entry *e) {
    wchar_t key[512], name[512];
    class_key(e, key, 512);
    before_name(e, name, 512);
    wchar_t *have = read_text(key, e->name);
    LSTATUS s = have ? write_text(BEFORE, name, have) : RegSetKeyValueW(HKEY_CURRENT_USER, BEFORE, name, REG_NONE, NULL, 0);
    free(have);
    return s;
}

// Removes a key if it is empty, and then does the same with each key above it.
static void prune(const wchar_t *path) {
    wchar_t key[512];
    wcscpy_s(key, 512, path);
    for (;;) {
        HKEY h;
        DWORD subs = 1, values = 1;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, key, 0, KEY_READ, &h) == ERROR_SUCCESS) {
            RegQueryInfoKeyW(h, NULL, NULL, NULL, &subs, NULL, NULL, &values, NULL, NULL, NULL, NULL);
            RegCloseKey(h);
            if (subs || values) return;
            RegDeleteKeyW(HKEY_CURRENT_USER, key);
        }
        wchar_t *cut = wcsrchr(key, L'\\');
        // Never goes above Software\Classes.
        if (!cut || (size_t)(cut - key) < wcslen(CLASSES)) return;
        *cut = 0;
    }
}

static void put_back(const Entry *e) {
    wchar_t key[512], name[512];
    class_key(e, key, 512);
    before_name(e, name, 512);
    wchar_t *old = read_text(BEFORE, name);
    if (old) write_text(key, e->name, old);
    else {
        RegDeleteKeyValueW(HKEY_CURRENT_USER, key, e->name);
        prune(key);
    }
    free(old);
}

static void forget(const Entry *e) {
    wchar_t name[512];
    before_name(e, name, 512);
    RegDeleteKeyValueW(HKEY_CURRENT_USER, BEFORE, name);
}

// ---------------------------------------------------------------- the `vein` command
//
// The name of the program file is VeinExplorer.exe, and no terminal looks for that name. A vein.cmd
// in %LOCALAPPDATA%\VeinExplorer\bin, with that folder on the user's PATH, makes `vein .` work in
// PowerShell and cmd. The shim calls the program by its real path. Thus, after a move or an update,
// it is only necessary to write the shim again (vein_default_refresh does this). There is never an
// old copy of the exe. The code also registers App Paths, so that the Run box and `Start-Process
// vein` find the program.

#define APP_PATHS L"Software\\Microsoft\\Windows\\CurrentVersion\\App Paths\\vein.exe"

static bool cli_dir(wchar_t *out, size_t cap) {
    PWSTR base = NULL;
    if (FAILED(SHGetKnownFolderPath(&FOLDERID_LocalAppData, 0, NULL, &base))) return false;
    int n = swprintf_s(out, cap, L"%ls\\VeinExplorer\\bin", base);
    CoTaskMemFree(base);
    return n > 0;
}

static bool cli_shim_path(wchar_t *out, size_t cap) {
    wchar_t dir[MAX_PATH * 2];
    return cli_dir(dir, MAX_PATH * 2) && swprintf_s(out, cap, L"%ls\\vein.cmd", dir) > 0;
}

static void cli_broadcast(void) {
    // Tells the open shells (and Explorer) that the user's PATH changed. Terminals that are
    // already open keep their initial PATH. A new terminal gets the new PATH.
    SendMessageTimeoutW(HWND_BROADCAST, WM_SETTINGCHANGE, 0, (LPARAM)L"Environment", SMTO_ABORTIFHUNG, 5000, NULL);
}

// True if one PATH entry is the same folder as `dir`, with or without %variables% in the text.
static bool path_entry_is(const wchar_t *entry, size_t len, const wchar_t *dir) {
    wchar_t raw[1024], grown[1024];
    if (len >= 1024) return false;
    memcpy(raw, entry, len * sizeof(wchar_t));
    raw[len] = 0;
    const wchar_t *text = raw;
    while (*text == L' ') text++;
    size_t tl = wcslen(text);
    while (tl && text[tl - 1] == L' ') tl--;
    raw[len] = 0;
    memcpy(grown, text, tl * sizeof(wchar_t));
    grown[tl] = 0;
    DWORD n = ExpandEnvironmentStringsW(grown, raw, 1024);
    const wchar_t *have = n && n < 1024 ? raw : grown;
    size_t hl = wcslen(have), dl = wcslen(dir);
    while (hl > 1 && have[hl - 1] == L'\\') hl--;
    while (dl > 1 && dir[dl - 1] == L'\\') dl--;
    return hl == dl && _wcsnicmp(have, dir, hl) == 0;
}

static bool user_path_has(const wchar_t *dir) {
    wchar_t *have = read_text(L"Environment", L"Path");
    bool found = false;
    if (have) {
        for (const wchar_t *p = have;;) {
            const wchar_t *semi = wcschr(p, L';');
            size_t len = semi ? (size_t)(semi - p) : wcslen(p);
            if (len && path_entry_is(p, len, dir)) { found = true; break; }
            if (!semi) break;
            p = semi + 1;
        }
    }
    free(have);
    return found;
}

static LSTATUS user_path_set(const wchar_t *text) {
    return RegSetKeyValueW(HKEY_CURRENT_USER, L"Environment", L"Path", REG_EXPAND_SZ, text, (DWORD)((wcslen(text) + 1) * sizeof(wchar_t)));
}

static LSTATUS user_path_add(const wchar_t *dir) {
    if (user_path_has(dir)) return ERROR_SUCCESS;
    wchar_t *have = read_text(L"Environment", L"Path");
    size_t cap = (have ? wcslen(have) : 0) + wcslen(dir) + 2;
    wchar_t *want = calloc(cap, sizeof(wchar_t));
    LSTATUS s = ERROR_OUTOFMEMORY;
    if (want) {
        // Our folder is first, and it contains only vein.cmd. cmd stops its read of PATH at a
        // malformed quote in an old entry, so cmd can miss a folder at the end.
        if (!have || !have[0]) wcscpy_s(want, cap, dir);
        else {
            wcscpy_s(want, cap, dir);
            wcscat_s(want, cap, L";");
            wcscat_s(want, cap, have);
        }
        s = user_path_set(want);
    }
    free(want);
    free(have);
    return s;
}

static LSTATUS user_path_remove(const wchar_t *dir) {
    wchar_t *have = read_text(L"Environment", L"Path");
    if (!have) return ERROR_SUCCESS;
    LSTATUS s = ERROR_SUCCESS;
    if (user_path_has(dir)) {
        wchar_t *want = calloc(wcslen(have) + 1, sizeof(wchar_t));
        s = ERROR_OUTOFMEMORY;
        if (want) {
            size_t used = 0;
            for (const wchar_t *p = have;;) {
                const wchar_t *semi = wcschr(p, L';');
                size_t len = semi ? (size_t)(semi - p) : wcslen(p);
                if (len && !path_entry_is(p, len, dir)) {
                    if (used) want[used++] = L';';
                    memcpy(want + used, p, len * sizeof(wchar_t));
                    used += len;
                }
                if (!semi) break;
                p = semi + 1;
            }
            want[used] = 0;
            s = user_path_set(want);
        }
        free(want);
    }
    free(have);
    return s;
}

static LSTATUS cli_write_shim(const wchar_t *exe) {
    wchar_t dir[MAX_PATH * 2], shim[MAX_PATH * 2], text[MAX_PATH * 3 + 512];
    if (!exe[0] || !cli_dir(dir, MAX_PATH * 2) || !cli_shim_path(shim, MAX_PATH * 2)) return ERROR_FILENAME_EXCED_RANGE;
    SHCreateDirectoryExW(NULL, dir, NULL);
    // `start` detaches the program. Without it, cmd (and PowerShell through cmd) waits until the
    // window closes. --help and --version do not use `start`, so that their text goes to the
    // terminal. The output of a detached program is lost.
    swprintf_s(text, MAX_PATH * 3 + 512,
        L"@echo off\r\n"
        L"if \"%%~1\"==\"\" goto launch\r\n"
        L"for %%%%a in (%%*) do if /i \"%%%%a\"==\"--help\" goto run\r\n"
        L"for %%%%a in (%%*) do if /i \"%%%%a\"==\"-h\" goto run\r\n"
        L"for %%%%a in (%%*) do if /i \"%%%%a\"==\"--version\" goto run\r\n"
        L"for %%%%a in (%%*) do if /i \"%%%%a\"==\"-V\" goto run\r\n"
        L":launch\r\n"
        L"start \"\" \"%ls\" %%*\r\n"
        L"exit /b\r\n"
        L":run\r\n"
        L"\"%ls\" %%*\r\n", exe, exe);
    int bytes = WideCharToMultiByte(CP_UTF8, 0, text, -1, NULL, 0, NULL, NULL);
    char *utf8 = bytes ? malloc((size_t)bytes) : NULL;
    if (!utf8) return ERROR_OUTOFMEMORY;
    WideCharToMultiByte(CP_UTF8, 0, text, -1, utf8, bytes, NULL, NULL);
    HANDLE f = CreateFileW(shim, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    LSTATUS s = f == INVALID_HANDLE_VALUE ? (LSTATUS)GetLastError() : ERROR_SUCCESS;
    if (!s) {
        DWORD wrote = 0;
        if (!WriteFile(f, utf8, (DWORD)(bytes - 1), &wrote, NULL) || wrote != (DWORD)(bytes - 1)) s = (LSTATUS)GetLastError();
        CloseHandle(f);
        if (s) DeleteFileW(shim);
    }
    free(utf8);
    return s;
}

// The text of the shim, or NULL if there is none. The caller must free it.
static wchar_t *cli_read_shim(void) {
    wchar_t shim[MAX_PATH * 2];
    if (!cli_shim_path(shim, MAX_PATH * 2)) return NULL;
    HANDLE f = CreateFileW(shim, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return NULL;
    char bytes[16384];
    DWORD got = 0;
    BOOL ok = ReadFile(f, bytes, sizeof bytes - 1, &got, NULL);
    CloseHandle(f);
    return ok && got ? widen((const uint8_t *)bytes, got) : NULL;
}

// True if the shim exists and calls this program, and its folder is on the user's PATH.
static bool cli_installed(const wchar_t *exe) {
    wchar_t dir[MAX_PATH * 2];
    if (!exe || !exe[0] || !cli_dir(dir, MAX_PATH * 2) || !user_path_has(dir)) return false;
    wchar_t *text = cli_read_shim();
    bool ours = text && StrStrIW(text, exe);
    free(text);
    return ours;
}

// True if the shim starts a different copy that still exists. That copy keeps control.
static bool cli_is_anothers(const wchar_t *exe) {
    static const wchar_t before[] = L"start \"\" \"";
    wchar_t *text = cli_read_shim();
    wchar_t *target = text ? StrStrIW(text, before) : NULL;
    wchar_t *end = target ? wcschr(target += wcslen(before), L'"') : NULL;
    if (end) *end = 0;
    bool anothers = end && _wcsicmp(target, exe) && PathFileExistsW(target);
    free(text);
    return anothers;
}

static LSTATUS cli_app_path(const wchar_t *exe, bool on) {
    if (on) {
        wchar_t dir[MAX_PATH];
        wcscpy_s(dir, MAX_PATH, exe);
        wchar_t *cut = wcsrchr(dir, L'\\');
        LSTATUS s = write_text(APP_PATHS, NULL, exe);
        if (!s && cut) {
            *cut = 0;
            s = write_text(APP_PATHS, L"Path", dir);
        }
        return s;
    }
    wchar_t *have = read_text(APP_PATHS, NULL);
    bool ours = have && !_wcsicmp(have, exe);
    free(have);
    return ours ? RegDeleteKeyW(HKEY_CURRENT_USER, APP_PATHS) : ERROR_SUCCESS;
}

// Puts `vein` on the user's PATH, or removes it. Returns the coded Windows error, the same as
// vein_default_set.
uint32_t vein_cli_set(uint32_t on) {
    const wchar_t *exe = own_exe();
    wchar_t dir[MAX_PATH * 2], shim[MAX_PATH * 2];
    if (!exe[0] || !cli_dir(dir, MAX_PATH * 2) || !cli_shim_path(shim, MAX_PATH * 2)) return blood_err(ERROR_FILENAME_EXCED_RANGE);
    LSTATUS s;
    if (on) {
        s = cli_write_shim(exe);
        if (!s) s = user_path_add(dir);
        if (!s) s = cli_app_path(exe, true);
        if (s) {
            DeleteFileW(shim);
            user_path_remove(dir);
            cli_app_path(exe, false);
        }
    } else {
        DeleteFileW(shim);
        s = user_path_remove(dir);
        cli_app_path(exe, false);
        RemoveDirectoryW(dir);
    }
    if (!s) cli_broadcast();
    return blood_err((uint32_t)s);
}

// ---------------------------------------------------------------- the switches

static bool available(const Entry *e) {
    DWORD n;
    if (e->which != DIALOGS) return true;
    return resource(k_entries[e->owner].holds == DLL64 ? L"DIALOG64" : L"DIALOG32", &n) != NULL;
}

static uint32_t state(const wchar_t *exe) {
    uint32_t on = 0;
    DWORD n;
    if (exe && is_ours(&k_entries[0], exe)) on |= FOLDERS;
    if (exe && is_ours(&k_entries[10], exe)) on |= WIN_E_KEY;
    if (exe && is_ours(&k_entries[13], exe)) on |= DIALOGS;
    if (resource(L"DIALOG64", &n)) on |= BUILT_IN;
    if (cli_installed(own_exe())) on |= CLI_ON;
    return on;
}

// The switches that are on, as the bits above. BUILT_IN when this build contains the Open dialog.
uint32_t vein_default_state(void) {
    wchar_t *exe = read_text(SETTINGS, L"Exe");
    uint32_t on = state(exe);
    free(exe);
    return on;
}

// Records the current values before the code replaces them. Skips our values, which already have a record.
static LSTATUS remember_all(uint32_t which, const wchar_t *exe) {
    LSTATUS s = ERROR_SUCCESS;
    for (size_t i = 0; s == ERROR_SUCCESS && i < ENTRIES; i++) {
        const Entry *e = &k_entries[i];
        if (e->which == which && !is_ours(&k_entries[e->owner], exe)) s = remember(e);
    }
    return s;
}

static LSTATUS turn_on(uint32_t which, const wchar_t *exe) {
    LSTATUS s = write_text(SETTINGS, L"Exe", exe);
    for (size_t i = 0; s == ERROR_SUCCESS && i < ENTRIES; i++) {
        const Entry *e = &k_entries[i];
        wchar_t key[512], text[MAX_PATH * 2];
        if (e->which != which || !available(e)) continue;
        if (!value_for(e, exe, text, MAX_PATH * 2, true)) { s = ERROR_WRITE_FAULT; break; }
        class_key(e, key, 512);
        s = write_text(key, e->name, text);
    }
    return s;
}

static void turn_off(uint32_t which, const wchar_t *exe) {
    bool ours[ENTRIES];
    for (size_t i = 0; i < ENTRIES; i++) ours[i] = is_ours(&k_entries[i], exe);
    // In reverse order, so that the code restores the DLL path before the other values of its key.
    for (size_t i = ENTRIES; i-- > 0;) {
        const Entry *e = &k_entries[i];
        if (e->which != which) continue;
        // If a different program changed this value later, the code must not change it.
        if (ours[e->owner]) put_back(e);
        forget(e);
    }
}

static const uint32_t k_switches[] = {FOLDERS, WIN_E_KEY, DIALOGS};

// Returns 0, or the Windows error. After an error, nothing is different.
uint32_t vein_default_set(uint32_t which, uint32_t on) {
    const wchar_t *exe = own_exe();
    DWORD n;
    if (!exe[0]) return ERROR_FILENAME_EXCED_RANGE;
    if (which == DIALOGS && on && !resource(L"DIALOG64", &n)) return ERROR_NOT_SUPPORTED;
    wchar_t *old = read_text(SETTINGS, L"Exe");
    LSTATUS s = ERROR_SUCCESS;
    uint32_t was = state(old);
    if (on) {
        s = remember_all(which, old);
        if (s == ERROR_SUCCESS) {
            s = turn_on(which, exe);
            if (s != ERROR_SUCCESS) turn_off(which, exe);
        }
        // All the switches use one program path, so the other switches must also get the new path.
        bool moved = s == ERROR_SUCCESS && old && _wcsicmp(old, exe);
        for (size_t i = 0; moved && i < 3; i++) if (k_switches[i] != which && (was & k_switches[i])) turn_on(k_switches[i], exe);
    } else if (old) turn_off(which, old);
    free(old);
    if (which == FOLDERS) SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, NULL, NULL);
    return blood_err((uint32_t)s);
}

// The uninstaller calls this first, because no entry in Windows can continue to point to this copy.
void vein_default_leave(void) {
    const wchar_t *exe = own_exe();
    wchar_t *in_charge = read_text(SETTINGS, L"Exe");
    bool ours = in_charge && exe[0] && !_wcsicmp(in_charge, exe);
    free(in_charge);
    for (size_t i = 0; ours && i < 3; i++) vein_default_set(k_switches[i], 0);
    if (cli_installed(exe)) vein_cli_set(0);
}

// The window calls this when it opens. It updates the path of a program that moved, and installs a newer DLL.
void vein_default_refresh(void) {
    wchar_t *old = read_text(SETTINGS, L"Exe");
    const wchar_t *exe = own_exe();
    bool same = old && !_wcsicmp(old, exe);
    // A second copy does not take control from the first copy if the first copy still exists.
    if (old && exe[0] && (same || !PathFileExistsW(old))) {
        uint32_t on = state(old);
        if ((on & FOLDERS) && !same) turn_on(FOLDERS, exe);
        if ((on & WIN_E_KEY) && !same) turn_on(WIN_E_KEY, exe);
        // Save dialogs came in a later version than Open dialogs, so an update can have more entries to replace.
        if ((on & DIALOGS) && (on & BUILT_IN) && remember_all(DIALOGS, old) == ERROR_SUCCESS) turn_on(DIALOGS, exe);
    }
    free(old);
    // The `vein` shim also gets the new path of the program, if the shim exists.
    wchar_t shim[MAX_PATH * 2];
    if (exe[0] && cli_shim_path(shim, MAX_PATH * 2) && PathFileExistsW(shim) && !cli_is_anothers(exe)) cli_write_shim(exe);
}

// ---------------------------------------------------------------- places that are not on disk

// Opens the Recycle Bin, Control Panel and similar places in Explorer. `Folder` also sends those
// places here, as "::{...}", and they have no path to list. Returns 1 when the place was one of them.
//
// The code names the Windows handler directly. If it started explorer.exe, Explorer would read
// `Folder` again and call this program again.
uint32_t vein_elsewhere(const uint8_t *place, size_t n) {
    if (n < 3 || memcmp(place, "::{", 3)) return 0;
    wchar_t *w = widen(place, n);
    HKEY windows = NULL;
    HRESULT com = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    LPITEMIDLIST id = NULL;
    if (w && SUCCEEDED(SHParseDisplayName(w, NULL, &id, 0, NULL))
        && RegOpenKeyExW(HKEY_LOCAL_MACHINE, CLASSES L"Folder", 0, KEY_READ, &windows) == ERROR_SUCCESS) {
        SHELLEXECUTEINFOW s = {.cbSize = sizeof s, .fMask = SEE_MASK_IDLIST | SEE_MASK_CLASSKEY | SEE_MASK_NOASYNC,
                               .lpVerb = L"open", .lpIDList = id, .hkeyClass = windows, .nShow = SW_SHOWNORMAL};
        ShellExecuteExW(&s);
        RegCloseKey(windows);
    }
    ILFree(id);
    free(w);
    if (SUCCEEDED(com)) CoUninitialize();
    return 1;
}
