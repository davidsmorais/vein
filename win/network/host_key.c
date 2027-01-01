// Tells if an SSH server is the same server as the last time. The server keys are in the file
// that all the user's SSH programs use. The code writes a new key there only after the user
// agrees.
#include "network.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TOOL_OUT 16384

static void key_tool(const wchar_t *name, wchar_t out[MAX_PATH]) {
    wchar_t system[MAX_PATH] = {0};
    GetSystemDirectoryW(system, MAX_PATH);
    swprintf(out, MAX_PATH, L"%ls\\OpenSSH\\%ls.exe", system, name);
}

bool key_tools_here(void) {
    wchar_t scan[MAX_PATH], gen[MAX_PATH];
    key_tool(L"ssh-keyscan", scan);
    key_tool(L"ssh-keygen", gen);
    return GetFileAttributesW(scan) != INVALID_FILE_ATTRIBUTES && GetFileAttributesW(gen) != INVALID_FILE_ATTRIBUTES;
}

static void known_hosts(wchar_t out[MAX_PATH]) {
    wchar_t home[MAX_PATH] = {0};
    GetEnvironmentVariableW(L"USERPROFILE", home, MAX_PATH);
    swprintf(out, MAX_PATH, L"%ls\\.ssh\\known_hosts", home);
}

// Adds the key types of `line` (host, type, key) to the list, with the names that the connection uses.
static void add_algorithm(const char *line, wchar_t *algorithms, size_t cap) {
    char kind[64];
    if (line[0] == '#' || sscanf_s(line, "%*s %63s", kind, (unsigned)sizeof kind) != 1) return;
    wchar_t wide[128];
    // An old key type, which servers use only with a newer signature.
    if (!strcmp(kind, "ssh-rsa")) wcscpy_s(wide, 128, L"rsa-sha2-512 rsa-sha2-256 ssh-rsa");
    else swprintf(wide, 128, L"%hs", kind);
    if (algorithms[0]) wcsncat_s(algorithms, cap, L" ", _TRUNCATE);
    wcsncat_s(algorithms, cap, wide, _TRUNCATE);
}

// Calls `add_algorithm` for each line of `text`.
static void read_algorithms(const char *text, wchar_t *algorithms, size_t cap) {
    algorithms[0] = 0;
    for (const char *line = text; line && *line; line = strchr(line, '\n'), line += line != NULL) add_algorithm(line, algorithms, cap);
}

static bool host_known(const NetAsk *ask, char *out) {
    wchar_t tool[MAX_PATH], file[MAX_PATH], command[1200];
    DWORD code = 1;
    key_tool(L"ssh-keygen", tool);
    known_hosts(file);
    if (ask->port && ask->port != 22) swprintf(command, 1200, L"\"%ls\" -F \"[%ls]:%u\" -f \"%ls\"", tool, ask->host, ask->port, file);
    else swprintf(command, 1200, L"\"%ls\" -F \"%ls\" -f \"%ls\"", tool, ask->host, file);
    return child_run(command, NULL, out, TOOL_OUT, &code) && code == 0 && out[0];
}

// The keys that the server shows, one per line, without the remarks between them.
static bool scan_keys(const NetAsk *ask, char *out) {
    wchar_t tool[MAX_PATH], command[1200];
    DWORD code = 1;
    key_tool(L"ssh-keyscan", tool);
    swprintf(command, 1200, L"\"%ls\" -T 5 -p %u \"%ls\"", tool, ask->port ? ask->port : 22, ask->host);
    char *raw = calloc(1, TOOL_OUT);
    out[0] = 0;
    if (raw && child_run(command, NULL, raw, TOOL_OUT, &code)) {
        char *rest = NULL;
        for (char *line = strtok_s(raw, "\r\n", &rest); line; line = strtok_s(NULL, "\r\n", &rest)) {
            if (line[0] == '#') continue;
            strcat_s(out, TOOL_OUT, line);
            strcat_s(out, TOOL_OUT, "\n");
        }
    }
    free(raw);
    return out[0] != 0;
}

static bool put_file(const wchar_t *path, DWORD access, DWORD how, const char *text) {
    HANDLE h = CreateFileW(path, access, FILE_SHARE_READ, NULL, how, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD sent;
    bool ok = WriteFile(h, text, (DWORD)strlen(text), &sent, NULL);
    CloseHandle(h);
    return ok;
}

// The short form of each key, which the owner of the server can compare: type and fingerprint.
static void fingerprints(const char *keys, wchar_t *out, size_t cap) {
    wchar_t dir[MAX_PATH], file[MAX_PATH], tool[MAX_PATH], command[1200];
    DWORD code = 1;
    out[0] = 0;
    if (!GetTempPathW(MAX_PATH, dir) || !GetTempFileNameW(dir, L"key", 0, file)) return;
    char *lines = calloc(1, TOOL_OUT);
    key_tool(L"ssh-keygen", tool);
    swprintf(command, 1200, L"\"%ls\" -lf \"%ls\"", tool, file);
    if (lines && put_file(file, GENERIC_WRITE, CREATE_ALWAYS, keys) && child_run(command, NULL, lines, TOOL_OUT, &code)) {
        char *rest = NULL;
        for (char *line = strtok_s(lines, "\r\n", &rest); line; line = strtok_s(NULL, "\r\n", &rest)) {
            char mark[128], *kind = strrchr(line, '(');
            if (!kind || sscanf_s(line, "%*s %127s", mark, (unsigned)sizeof mark) != 1) continue;
            kind[strcspn(kind, ")")] = 0;
            wchar_t wide[256];
            swprintf(wide, 256, L"%ls%hs %hs", out[0] ? L"\n" : L"", kind + 1, mark);
            wcsncat_s(out, cap, wide, _TRUNCATE);
        }
    }
    free(lines);
    DeleteFileW(file);
}

// True if the user agreed to all the fingerprints. The server can list them in a different order.
static bool all_agreed(const wchar_t *found, const wchar_t *agreed) {
    wchar_t *lines = _wcsdup(found), *rest = NULL;
    bool ok = lines && found[0];
    for (wchar_t *line = lines ? wcstok_s(lines, L"\n", &rest) : NULL; line; line = wcstok_s(NULL, L"\n", &rest)) if (!wcsstr(agreed, line)) ok = false;
    free(lines);
    return ok;
}

static bool remember_host(const char *keys) {
    wchar_t file[MAX_PATH], dir[MAX_PATH];
    known_hosts(file);
    wcscpy_s(dir, MAX_PATH, file);
    *wcsrchr(dir, L'\\') = 0;
    CreateDirectoryW(dir, NULL);
    // The last line of the file can be without a line end. An empty line causes no problem.
    return put_file(file, FILE_APPEND_DATA, OPEN_ALWAYS, "\n") && put_file(file, FILE_APPEND_DATA, OPEN_ALWAYS, keys);
}

// True if the connection can continue. `algorithms` gets the known key types. Without them, the
// server can select an unknown type, and then the connection identifies it as a different
// computer.
bool host_trusted(const NetAsk *ask, wchar_t *algorithms, size_t cap, NetAnswer *answer) {
    char *keys = calloc(1, TOOL_OUT);
    bool ok = keys && host_known(ask, keys);
    if (keys && !ok && scan_keys(ask, keys)) {
        fingerprints(keys, answer->text, NET_TEXT);
        ok = ask->trusted[0] && all_agreed(answer->text, ask->trusted) && remember_host(keys);
        if (!ok) answer->outcome = NET_STRANGER;
    } else if (!ok) answer->code = blood_err(ERROR_BAD_NETPATH);
    if (ok) read_algorithms(keys, algorithms, cap);
    free(keys);
    return ok;
}
