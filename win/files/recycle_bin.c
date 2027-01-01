// The Recycle Bin: lists it, restores its items, and fills it in one step.
//
// Each drive keeps deleted items in `$Recycle.Bin\<user>`. `$Rxxxxxx.ext` is the item itself.
// `$Ixxxxxx.ext` tells where the item came from, its size and when the user deleted it. Thus, on local
// drives, one rename can recycle a folder of any size. `vein_delete`, which asks Windows, does all the
// unusual cases: network drives, system folders, files in the cloud, bins that are full or set to off,
// and all items that fail here.
#include "tree.h"
#include <bcrypt.h>
#include <sddl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void erase_tree(const wchar_t *path, Blob *failures); // erase.c

#pragma pack(push, 1)
typedef struct BinInfo {
    int64_t version; // 2 from Windows 10
    int64_t size;
    FILETIME when;
    uint32_t chars; // of the path that follows, with its NUL
} BinInfo;
#pragma pack(pop)

// `X:\$Recycle.Bin\S-1-5-...`, if this user already has a bin there.
static bool bin_of(wchar_t drive, wchar_t out[MAX_PATH]) {
    static wchar_t sid[128];
    if (!sid[0]) {
        HANDLE token = NULL;
        BYTE buf[256];
        DWORD got = 0;
        LPWSTR text = NULL;
        if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return false;
        if (GetTokenInformation(token, TokenUser, buf, sizeof buf, &got) && ConvertSidToStringSidW(((TOKEN_USER *)buf)->User.Sid, &text)) {
            wcsncpy_s(sid, 128, text, _TRUNCATE);
            LocalFree(text);
        }
        CloseHandle(token);
        if (!sid[0]) return false;
    }
    swprintf(out, MAX_PATH, L"%lc:\\$Recycle.Bin\\%ls", drive, sid);
    DWORD a = GetFileAttributesW(out);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

// Reads a `$I` file. The caller must free `*from`.
static bool read_info(const wchar_t *path, BinInfo *info, wchar_t **from) {
    HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD got = 0;
    memset(info, 0, sizeof *info);
    *from = NULL;
    // Version 1 has no length, because the path always has 260 characters.
    DWORD head = offsetof(BinInfo, chars);
    bool ok = ReadFile(h, info, head, &got, NULL) && got == head && (info->version == 1 || info->version == 2);
    if (ok && info->version == 1) info->chars = MAX_PATH;
    else if (ok) ok = ReadFile(h, &info->chars, 4, &got, NULL) && got == 4;
    ok = ok && info->chars > 1 && info->chars < 32768;
    if (ok && (*from = calloc(info->chars + 1, sizeof(wchar_t)))) ok = ReadFile(h, *from, info->chars * sizeof(wchar_t), &got, NULL) && got >= 2 * sizeof(wchar_t);
    CloseHandle(h);
    if (!ok) { free(*from); *from = NULL; }
    return ok && *from;
}

static bool drive_is_fixed(wchar_t drive) {
    wchar_t root[] = {drive, L':', L'\\', 0};
    return GetDriveTypeW(root) == DRIVE_FIXED;
}

// Records: u8 is folder, u64 size, u64 unix ns of the deletion, path NUL (the current location),
// path NUL (the original location).
uint64_t vein_bin_list(void) {
    Blob *b = blob_new();
    DWORD mask = GetLogicalDrives();
    for (wchar_t drive = L'A'; b && drive <= L'Z'; drive++) {
        wchar_t bin[MAX_PATH], find[MAX_PATH + 8];
        if (!(mask >> (drive - L'A') & 1) || !drive_is_fixed(drive) || !drive_answers(drive) || !bin_of(drive, bin)) continue;
        swprintf(find, MAX_PATH + 8, L"%ls\\$I*", bin);
        WIN32_FIND_DATAW fd;
        HANDLE h = FindFirstFileW(find, &fd);
        if (h == INVALID_HANDLE_VALUE) continue;
        do {
            BinInfo info;
            wchar_t *from = NULL, *note = path_join(bin, fd.cFileName);
            if (note && read_info(note, &info, &from)) {
                wcsrchr(note, L'\\')[2] = L'R';
                DWORD a = GetFileAttributesW(note);
                if (a != INVALID_FILE_ATTRIBUTES) {
                    uint8_t dir = (a & FILE_ATTRIBUTE_DIRECTORY) != 0;
                    ULARGE_INTEGER t = {.LowPart = info.when.dwLowDateTime, .HighPart = info.when.dwHighDateTime};
                    uint64_t size = (uint64_t)info.size, ns = (t.QuadPart - 116444736000000000ull) * 100;
                    blob_put(b, &dir, 1);
                    blob_put(b, &size, 8);
                    blob_put(b, &ns, 8);
                    blob_put_wide(b, note);
                    blob_put_wide(b, from);
                }
            }
            free(from);
            free(note);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    return (uint64_t)(uintptr_t)b;
}

// Changes a `$R` path, in the same buffer, into the path of its note.
static wchar_t *note_of(wchar_t *kept) {
    wchar_t *name = wcsrchr(kept, L'\\');
    if (!name || name[1] != L'$' || name[2] != L'R') return NULL;
    name[2] = L'I';
    return kept;
}

// Puts `kept`, a path from `vein_bin_list`, at `to`, which must not exist.
uint32_t vein_bin_restore(const uint8_t *kept, size_t kn, const uint8_t *to, size_t tn) {
    wchar_t *k = widen_path(kept, kn), *t = widen_path(to, tn);
    uint32_t err = blood_err(ERROR_INVALID_NAME);
    if (k && t) {
        err = MoveFileExW(k, t, 0) ? 0 : blood_err(GetLastError());
        if (!err) {
            SHChangeNotify(SHCNE_CREATE, SHCNF_PATHW, t, NULL);
            wchar_t *note = note_of(k);
            if (note) DeleteFileW(note);
        }
    }
    free(k);
    free(t);
    return err;
}

// Permanently deletes items in the bin, with their notes.
uint64_t vein_bin_erase(const uint8_t *list, size_t n) {
    Blob *out = blob_new();
    for (size_t i = 0; out && i < n;) {
        size_t len = strnlen((const char *)list + i, n - i), before = out->len;
        wchar_t *w = widen_path(list + i, len);
        if (w) {
            erase_tree(w, out);
            wchar_t *note = out->len == before ? note_of(w) : NULL;
            if (note) DeleteFileW(note);
        }
        free(w);
        i += len + 1;
    }
    SHChangeNotify(SHCNE_UPDATEDIR, SHCNF_IDLIST, NULL, NULL);
    return (uint64_t)(uintptr_t)out;
}

static bool policy_says(HKEY root, const wchar_t *key, const wchar_t *value) {
    DWORD on = 0, size = sizeof on;
    return RegGetValueW(root, key, value, RRF_RT_REG_DWORD, NULL, &on, &size) == ERROR_SUCCESS && on;
}

// The maximum size that the user set for the bin of a drive, in bytes. 0 when the bin keeps no items.
static uint64_t bin_room(wchar_t drive) {
    static const wchar_t policies[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Policies\\Explorer";
    if (policy_says(HKEY_CURRENT_USER, policies, L"NoRecycleFiles") || policy_says(HKEY_LOCAL_MACHINE, policies, L"NoRecycleFiles")) return 0;
    wchar_t root[] = {drive, L':', L'\\', 0}, volume[64] = {0}, key[200];
    if (!GetVolumeNameForVolumeMountPointW(root, volume, 64)) return 0;
    wchar_t *open = wcschr(volume, L'{'), *shut = wcschr(volume, L'}');
    if (!open || !shut) return 0;
    shut[1] = 0;
    swprintf(key, 200, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\BitBucket\\Volume\\%ls", open);
    if (policy_says(HKEY_CURRENT_USER, key, L"NukeOnDelete")) return 0;
    DWORD mb = 0, size = sizeof mb;
    // Windows writes the limit when it uses the bin for the first time. Without a limit, let Windows recycle the item.
    if (RegGetValueW(HKEY_CURRENT_USER, key, L"MaxCapacity", RRF_RT_REG_DWORD, NULL, &mb, &size) != ERROR_SUCCESS) return 0;
    return (uint64_t)mb * 1024 * 1024;
}

static uint64_t bin_used(wchar_t drive) {
    wchar_t root[] = {drive, L':', L'\\', 0};
    SHQUERYRBINFO q = {.cbSize = sizeof q};
    return SUCCEEDED(SHQueryRecycleBinW(root, &q)) ? (uint64_t)q.i64Size : UINT64_MAX / 2;
}

// Folders that have a Windows warning, or that programs expect to find.
static bool is_special(const wchar_t *path) {
    static const KNOWNFOLDERID *const ids[] = {&FOLDERID_Profile, &FOLDERID_Desktop, &FOLDERID_Documents, &FOLDERID_Downloads, &FOLDERID_Pictures,
        &FOLDERID_Music, &FOLDERID_Videos, &FOLDERID_LocalAppData, &FOLDERID_RoamingAppData, &FOLDERID_Windows, &FOLDERID_ProgramFiles, &FOLDERID_ProgramFilesX86, &FOLDERID_ProgramData};
    size_t n = wcslen(path);
    if (n < 4) return true;
    for (size_t i = 0; i < sizeof ids / sizeof ids[0]; i++) {
        PWSTR w = NULL;
        bool hit = SUCCEEDED(SHGetKnownFolderPath(ids[i], 0, NULL, &w)) && w && !_wcsnicmp(w, path, n) && (!w[n] || w[n] == L'\\');
        CoTaskMemFree(w);
        if (hit) return true;
    }
    return false;
}

static bool write_note(const wchar_t *path, const wchar_t *from, uint64_t size) {
    BinInfo info = {.version = 2, .size = (int64_t)size, .chars = (uint32_t)wcslen(from) + 1};
    GetSystemTimeAsFileTime(&info.when);
    HANDLE h = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD put = 0;
    bool ok = WriteFile(h, &info, sizeof info, &put, NULL) && WriteFile(h, from, info.chars * sizeof(wchar_t), &put, NULL);
    CloseHandle(h);
    if (!ok) DeleteFileW(path);
    return ok;
}

// Two free names in the bin that make a pair.
static bool pair_names(const wchar_t *bin, const wchar_t *ext, wchar_t **kept, wchar_t **note) {
    static const wchar_t letters[] = L"ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
    uint8_t dice[6];
    wchar_t name[MAX_PATH] = L"$R";
    if (BCryptGenRandom(NULL, dice, sizeof dice, BCRYPT_USE_SYSTEM_PREFERRED_RNG)) return false;
    for (int i = 0; i < 6; i++) name[2 + i] = letters[dice[i] % 36];
    if (wcslen(ext) < 100) wcscat_s(name, MAX_PATH, ext);
    *kept = path_join(bin, name);
    name[1] = L'I';
    *note = path_join(bin, name);
    return *kept && *note && GetFileAttributesW(*kept) == INVALID_FILE_ATTRIBUTES;
}

// Moves `path` into the bin at `bin`. Returns its new location, or NULL when Windows must do it.
static wchar_t *recycle(const wchar_t *path, const wchar_t *bin, uint64_t *room) {
    DWORD a = GetFileAttributesW(path);
    if (a == INVALID_FILE_ATTRIBUTES || (a & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_OFFLINE | FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS | FILE_ATTRIBUTE_RECALL_ON_OPEN | FILE_ATTRIBUTE_SYSTEM))) return NULL;
    uint64_t size = tree_size(path, NULL);
    if (size > *room) return NULL;
    wchar_t *kept = NULL, *note = NULL;
    bool ok = pair_names(bin, a & FILE_ATTRIBUTE_DIRECTORY ? L"" : PathFindExtensionW(path), &kept, &note) && write_note(note, path, size);
    if (ok && !MoveFileExW(path, kept, 0)) {
        DeleteFileW(note);
        ok = false;
    }
    free(note);
    if (!ok) { free(kept); return NULL; }
    *room -= size;
    SHChangeNotify(a & FILE_ATTRIBUTE_DIRECTORY ? SHCNE_RMDIR : SHCNE_DELETE, SHCNF_PATHW, path, NULL);
    return kept;
}

// Recycles the items that it can from a list of paths with a NUL between them. For each recycled
// path, returns the original location and the new location, with a NUL after each one. The other
// items stay in their place for `vein_delete`.
uint64_t vein_bin_put(const uint8_t *list, size_t n) {
    Blob *out = blob_new();
    // An empty result leaves all the items to Windows.
    if (!work_rule(RULE_FAST_BIN)) return (uint64_t)(uintptr_t)out;
    wchar_t drive = 0, bin[MAX_PATH] = L"";
    uint64_t room = 0;
    for (size_t i = 0; out && i < n;) {
        size_t len = strnlen((const char *)list + i, n - i);
        wchar_t *w = widen(list + i, len);
        i += len + 1;
        // Explorer cannot show or restore a path longer than 248 characters.
        bool plain = w && wcslen(w) < 248 && w[0] && w[1] == L':' && w[2] == L'\\' && !is_special(w);
        if (plain && towupper(w[0]) != drive) {
            drive = (wchar_t)towupper(w[0]);
            uint64_t all = drive_is_fixed(drive) && bin_of(drive, bin) ? bin_room(drive) : 0, used = all ? bin_used(drive) : 0;
            room = all > used ? all - used : 0;
        }
        wchar_t *kept = plain && room ? recycle(w, bin, &room) : NULL;
        if (kept) {
            blob_put_wide(out, w);
            blob_put_wide(out, kept);
        }
        free(kept);
        free(w);
    }
    return (uint64_t)(uintptr_t)out;
}

uint32_t vein_bin_empty(void) {
    HRESULT hr = SHEmptyRecycleBinW(g_hwnd, NULL, SHERB_NOCONFIRMATION | SHERB_NOPROGRESSUI | SHERB_NOSOUND);
    // For an empty bin, Windows returns a special error.
    return SUCCEEDED(hr) || hr == E_UNEXPECTED ? 0 : HRESULT_FACILITY(hr) == FACILITY_WIN32 ? blood_err((uint32_t)HRESULT_CODE(hr)) : (uint32_t)hr;
}
