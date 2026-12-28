// Makes VeinExplorer the program Windows uses for folders and for Open and Save dialogs, and undoes it.
//
// Only the current user's registry is touched. What was there before is kept under `Before`, so
// turning a switch off gives folders back to the program that had them.
#include "vein_win.h"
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
#define WIN_E L"{52205FD8-5DFB-447D-801A-D0B52F2E83E1}"  // what Win+E opens

enum { FOLDERS = 1, DIALOGS = 2, BUILT_IN = 4 };
// What a value holds: fixed text, this program with or without a folder, or a dialog DLL.
typedef enum { TEXT, OPEN, START, DLL64, DLL32 } Holds;

// `owner` is the entry that tells whether the whole group is still ours.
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
    {FOLDERS, 10, L"CLSID\\" WIN_E L"\\shell\\opennewwindow\\command", NULL, START, NULL},
    {FOLDERS, 10, L"CLSID\\" WIN_E L"\\shell\\opennewwindow\\command", L"DelegateExecute", TEXT, L""},
    // Last, so that a program never finds the class half set up.
    {DIALOGS, 13, L"CLSID\\" DIALOG L"\\InprocServer32", L"ThreadingModel", TEXT, L"Apartment"},
    {DIALOGS, 13, L"CLSID\\" DIALOG L"\\InprocServer32", NULL, DLL64, NULL},
    {DIALOGS, 15, L"WOW6432Node\\CLSID\\" DIALOG L"\\InprocServer32", L"ThreadingModel", TEXT, L"Apartment"},
    {DIALOGS, 15, L"WOW6432Node\\CLSID\\" DIALOG L"\\InprocServer32", NULL, DLL32, NULL},
    // "Show in folder" in browsers and other programs asks for `Folder`, not `Directory`. It also
    // covers places that are not on disk, which `vein_elsewhere` hands back to Windows.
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

// ---------------------------------------------------------------- the DLLs carried inside this program

static const void *resource(const wchar_t *name, DWORD *size) {
    HRSRC r = FindResourceW(NULL, name, (LPCWSTR)RT_RCDATA);
    HGLOBAL g = r ? LoadResource(NULL, r) : NULL;
    *size = r ? SizeofResource(NULL, r) : 0;
    return g ? LockResource(g) : NULL;
}

// Where a DLL belongs. The folder is named after its contents, so a new version never has to
// replace a file that some program has loaded.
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

// Whether this value is the one VeinExplorer wrote for the program at `exe`.
static bool is_ours(const Entry *e, const wchar_t *exe) {
    wchar_t key[512], want[MAX_PATH * 2];
    class_key(e, key, 512);
    wchar_t *have = read_text(key, e->name);
    bool ours = false;
    // Any version of the DLL counts, since an update changes its folder.
    if (have && (e->holds == DLL64 || e->holds == DLL32)) ours = StrStrIW(have, L"\\VeinExplorer\\dialog\\") != NULL;
    else if (have && exe && value_for(e, exe, want, MAX_PATH * 2, false)) ours = !_wcsicmp(have, want);
    free(have);
    return ours;
}

// Notes the value that is there now, or that there is none.
static LSTATUS remember(const Entry *e) {
    wchar_t key[512], name[512];
    class_key(e, key, 512);
    before_name(e, name, 512);
    wchar_t *have = read_text(key, e->name);
    LSTATUS s = have ? write_text(BEFORE, name, have) : RegSetKeyValueW(HKEY_CURRENT_USER, BEFORE, name, REG_NONE, NULL, 0);
    free(have);
    return s;
}

// Removes a key and the ones above it for as long as they hold nothing.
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
        // Never past Software\Classes.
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
    if (exe && is_ours(&k_entries[13], exe)) on |= DIALOGS;
    if (resource(L"DIALOG64", &n)) on |= BUILT_IN;
    return on;
}

// What is on: 1 folders, 2 Open and Save dialogs. 4 when this build carries the Open dialog.
uint32_t vein_default_state(void) {
    wchar_t *exe = read_text(SETTINGS, L"Exe");
    uint32_t on = state(exe);
    free(exe);
    return on;
}

// Notes what is there before it is taken over. What is already ours was noted back then.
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
    // Backwards, so the DLL's own value goes before the rest of its key.
    for (size_t i = ENTRIES; i-- > 0;) {
        const Entry *e = &k_entries[i];
        if (e->which != which) continue;
        // Another program has taken this over since, and it is no longer ours to change.
        if (ours[e->owner]) put_back(e);
        forget(e);
    }
}

// Answers 0, or the Windows error, in which case nothing has changed.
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
        // Both switches go by one address, so the other one follows.
        uint32_t other = which == FOLDERS ? DIALOGS : FOLDERS;
        if (s == ERROR_SUCCESS && (was & other) && old && _wcsicmp(old, exe)) turn_on(other, exe);
    } else if (old) turn_off(which, old);
    free(old);
    if (which == FOLDERS) SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, NULL, NULL);
    return blood_err((uint32_t)s);
}

// Called when the window opens: follows a program that was moved, and brings in a newer DLL.
void vein_default_refresh(void) {
    wchar_t *old = read_text(SETTINGS, L"Exe");
    const wchar_t *exe = own_exe();
    bool same = old && !_wcsicmp(old, exe);
    // A second copy leaves the first one in charge for as long as that exists.
    if (old && exe[0] && (same || !PathFileExistsW(old))) {
        uint32_t on = state(old);
        if ((on & FOLDERS) && !same) turn_on(FOLDERS, exe);
        // Save dialogs came later than Open dialogs, so an update may have more to take over.
        if ((on & DIALOGS) && (on & BUILT_IN) && remember_all(DIALOGS, old) == ERROR_SUCCESS) turn_on(DIALOGS, exe);
    }
    free(old);
}

// ---------------------------------------------------------------- places that are not on disk

// Opens the Recycle Bin, Control Panel and the like in Explorer. `Folder` sends those here too, as
// "::{...}", and there is no path to list. Answers 1 when the place was one of them.
//
// It names Windows' own handler, because starting explorer.exe would look `Folder` up again and
// come straight back.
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
