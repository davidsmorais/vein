// Looks for a newer release on GitHub, and swaps this program for it.
//
// A running exe can't be written over, but it can be renamed. The new one is downloaded beside it,
// checked against the release's SHA256SUMS.txt, and moved into its place. The next start deletes
// the renamed one.
#include "../core/vein_win.h"
#include <bcrypt.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <winhttp.h>

#define RELEASES L"https://github.com/davidsmorais/vein/releases"
#define DOWNLOAD_MAX (128u << 20)

// 'F' and a result, or 'E' and why there is none, as `read_brought` takes them.
static uint64_t reply(char kind, const wchar_t *text) {
    Blob *b = blob_new();
    if (!b) return 0;
    blob_put(b, &kind, 1);
    blob_put_wide(b, text);
    return (uint64_t)(uintptr_t)b;
}

// Asks for `url`, following redirects. `body` may be NULL to ask for the headers alone, and `landed`
// gets the address the redirects ended at.
static bool get(const wchar_t *url, Blob *body, wchar_t *landed, DWORD landed_cap) {
    wchar_t host[256], path[2048];
    URL_COMPONENTSW u = {.dwStructSize = sizeof u, .lpszHostName = host, .dwHostNameLength = 256, .lpszUrlPath = path, .dwUrlPathLength = 2048};
    if (!WinHttpCrackUrl(url, 0, 0, &u)) return false;
    HINTERNET net = WinHttpOpen(L"VeinExplorer", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (net) WinHttpSetTimeouts(net, 10000, 10000, 15000, 20000);
    HINTERNET con = net ? WinHttpConnect(net, host, u.nPort, 0) : NULL;
    HINTERNET req = con ? WinHttpOpenRequest(con, body ? L"GET" : L"HEAD", path, NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                             u.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0) : NULL;
    DWORD status = 0, size = sizeof status;
    bool ok = req && WinHttpSendRequest(req, WINHTTP_NO_ADDITIONAL_HEADERS, 0, NULL, 0, 0, 0) && WinHttpReceiveResponse(req, NULL)
        && WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, NULL, &status, &size, NULL) && status == 200;
    if (ok && landed) {
        DWORD n = landed_cap * sizeof(wchar_t);
        ok = WinHttpQueryOption(req, WINHTTP_OPTION_URL, landed, &n);
    }
    if (ok && body) {
        uint8_t buf[16384];
        DWORD got = 0;
        while ((ok = WinHttpReadData(req, buf, sizeof buf, &got)) && got) {
            ok = body->len + got <= DOWNLOAD_MAX && blob_put(body, buf, got);
            if (!ok) break;
        }
    }
    if (req) WinHttpCloseHandle(req);
    if (con) WinHttpCloseHandle(con);
    if (net) WinHttpCloseHandle(net);
    return ok;
}

// The newest release's tag, read from where `releases/latest` redirects to.
uint64_t vein_update_check(void) {
    wchar_t at[1024] = L"";
    if (!get(RELEASES L"/latest", NULL, at, 1024)) return reply('E', L"GitHub could not be reached.");
    const wchar_t *tag = wcsstr(at, L"/releases/tag/");
    if (!tag) return reply('E', L"No release was found.");
    return reply('F', tag + wcslen(L"/releases/tag/"));
}

// The hash that SHA256SUMS.txt gives for the program.
static bool listed_hash(const Blob *sums, char out[65]) {
    const char *p = (const char *)sums->data, *end = p + sums->len;
    while (p < end) {
        const char *nl = memchr(p, '\n', (size_t)(end - p));
        const char *stop = nl ? nl : end;
        size_t len = (size_t)(stop - p);
        while (len && p[len - 1] == '\r') len--;
        const size_t name = sizeof "VeinExplorer.exe" - 1;
        if (len > 64 + name && !memcmp(p + len - name, "VeinExplorer.exe", name)) {
            memcpy(out, p, 64);
            out[64] = 0;
            return true;
        }
        p = stop + 1;
    }
    return false;
}

static bool matches(const Blob *file, const char want[65]) {
    uint8_t hash[32];
    if (BCryptHash(BCRYPT_SHA256_ALG_HANDLE, NULL, 0, file->data, (ULONG)file->len, hash, sizeof hash)) return false;
    char have[65];
    for (int i = 0; i < 32; i++) sprintf_s(have + i * 2, 3, "%02x", hash[i]);
    return !_stricmp(have, want);
}

static bool own_exe(wchar_t out[MAX_PATH]) {
    DWORD n = GetModuleFileNameW(NULL, out, MAX_PATH);
    return n && n < MAX_PATH;
}

static bool write_file(const wchar_t *path, const Blob *b) {
    HANDLE f = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return false;
    DWORD wrote = 0;
    bool ok = WriteFile(f, b->data, (DWORD)b->len, &wrote, NULL) && wrote == b->len;
    CloseHandle(f);
    if (!ok) DeleteFileW(path);
    return ok;
}

static uint64_t swap_in(const Blob *file) {
    wchar_t exe[MAX_PATH], fresh[MAX_PATH + 40], old[MAX_PATH + 40];
    if (!own_exe(exe)) return reply('E', L"VeinExplorer's own path is too long to update.");
    swprintf_s(fresh, MAX_PATH + 40, L"%ls.new", exe);
    swprintf_s(old, MAX_PATH + 40, L"%ls.old-%llu", exe, (unsigned long long)GetTickCount64());
    const wchar_t *stuck = L"VeinExplorer can't write to its folder. Get the new version from GitHub.";
    if (!write_file(fresh, file)) return reply('E', stuck);
    if (!MoveFileExW(exe, old, 0)) {
        DeleteFileW(fresh);
        return reply('E', stuck);
    }
    if (!MoveFileExW(fresh, exe, 0)) {
        MoveFileExW(old, exe, 0);
        DeleteFileW(fresh);
        return reply('E', stuck);
    }
    return reply('F', exe);
}

// Downloads release `version` and puts it where this program is.
uint64_t vein_update_install(const uint8_t *version, size_t n) {
    // It goes into an address, so only what a tag like `v1.2.3-alpha.1` is made of gets through.
    const wchar_t *unknown = L"That version number is not one VeinExplorer knows.";
    wchar_t tag[33] = L"";
    if (!n || n >= 33 || !isalnum(version[0])) return reply('E', unknown);
    for (size_t i = 0; i < n; i++) {
        if (!isalnum(version[i]) && version[i] != '.' && version[i] != '-') return reply('E', unknown);
        tag[i] = version[i];
    }
    wchar_t sums_url[256], exe_url[256];
    swprintf_s(sums_url, 256, RELEASES L"/download/%ls/SHA256SUMS.txt", tag);
    swprintf_s(exe_url, 256, RELEASES L"/download/%ls/VeinExplorer.exe", tag);
    Blob *sums = blob_new(), *file = blob_new();
    char want[65];
    uint64_t out;
    if (!sums || !file) out = reply('E', L"There is not enough memory.");
    else if (!get(sums_url, sums, NULL, 0) || !get(exe_url, file, NULL, 0)) out = reply('E', L"The download failed.");
    else if (!listed_hash(sums, want) || !matches(file, want)) out = reply('E', L"The download does not match its checksum.");
    else out = swap_in(file);
    blob_drop(sums);
    blob_drop(file);
    return out;
}

uint32_t vein_update_can(void) { return 1; }

// Starts the program that is now at this path, and closes this window. The new one waits for this
// process to end, so that it comes up as the first window with the same tabs.
uint32_t vein_update_restart(void) {
    wchar_t exe[MAX_PATH], line[MAX_PATH + 48];
    if (!own_exe(exe) || !g_hwnd) return 1;
    swprintf_s(line, MAX_PATH + 48, L"\"%ls\" --after=%lu", exe, GetCurrentProcessId());
    STARTUPINFOW si = {.cb = sizeof si};
    PROCESS_INFORMATION pi;
    if (!CreateProcessW(exe, line, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) return blood_err(GetLastError());
    AllowSetForegroundWindow(pi.dwProcessId);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    PostMessageW(g_hwnd, WM_CLOSE, 0, 0);
    return 0;
}

// Called before anything else: waits for the version being replaced, then clears it away.
void vein_update_settle(void) {
    const wchar_t *after = wcsstr(GetCommandLineW(), L" --after=");
    if (after) {
        HANDLE old = OpenProcess(SYNCHRONIZE, FALSE, wcstoul(after + 9, NULL, 10));
        if (old) {
            WaitForSingleObject(old, 30000);
            CloseHandle(old);
        }
    }
    wchar_t exe[MAX_PATH], find[MAX_PATH + 16];
    if (!own_exe(exe)) return;
    swprintf_s(find, MAX_PATH + 16, L"%ls.old-*", exe);
    WIN32_FIND_DATAW d;
    HANDLE h = FindFirstFileW(find, &d);
    if (h == INVALID_HANDLE_VALUE) return;
    wchar_t *slash = wcsrchr(exe, L'\\');
    if (slash) {
        slash[1] = 0;
        // One still in use by another window stays until a later start.
        do {
            swprintf_s(find, MAX_PATH + 16, L"%ls%ls", exe, d.cFileName);
            DeleteFileW(find);
        } while (FindNextFileW(h, &d));
    }
    FindClose(h);
}
