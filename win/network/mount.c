// SFTP, WebDAV and FTP servers as drives, through rclone and WinFsp, two free programs that the user
// installs. Each drive has its own rclone, which continues after the window closes. A small file records
// which rclone it is.
#include "network.h"
#include <stdio.h>
#include <stdlib.h>

#define PATIENCE_MS 45000
#define STEP_MS 100
#define LOG_BYTES 8192

static bool is_file(const wchar_t *path) {
    DWORD attrs = GetFileAttributesW(path);
    return attrs != INVALID_FILE_ATTRIBUTES && !(attrs & FILE_ATTRIBUTE_DIRECTORY);
}

static bool find_rclone(wchar_t out[MAX_PATH]) {
    if (SearchPathW(NULL, L"rclone.exe", NULL, MAX_PATH, out, NULL)) return true;
    // The folder where winget installs it. A program that started before the installation does not have this folder on its PATH.
    wchar_t local[MAX_PATH];
    if (!GetEnvironmentVariableW(L"LOCALAPPDATA", local, MAX_PATH)) return false;
    swprintf(out, MAX_PATH, L"%ls\\Microsoft\\WinGet\\Links\\rclone.exe", local);
    return is_file(out);
}

static bool winfsp_here(void) {
    HKEY key;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\WinFsp", 0, KEY_READ | KEY_WOW64_32KEY, &key)) return false;
    RegCloseKey(key);
    return true;
}

bool mounts_here(void) {
    wchar_t rclone[MAX_PATH];
    return find_rclone(rclone) && winfsp_here() && key_tools_here();
}

// ---- the file that records the program of a drive

static bool note_path(wchar_t letter, const wchar_t *ending, wchar_t out[MAX_PATH]) {
    wchar_t local[MAX_PATH];
    if (!GetEnvironmentVariableW(L"LOCALAPPDATA", local, MAX_PATH)) return false;
    swprintf(out, MAX_PATH, L"%ls\\VeinExplorer", local);
    CreateDirectoryW(out, NULL);
    wcscat_s(out, MAX_PATH, L"\\network");
    CreateDirectoryW(out, NULL);
    size_t n = wcslen(out);
    swprintf(out + n, MAX_PATH - n, L"\\%lc.%ls", letter, ending);
    return true;
}

// Windows can use a process number again for a different program. The number together with the start time is unique.
static uint64_t began_at(HANDLE program) {
    FILETIME began = {0}, x, y, z;
    GetProcessTimes(program, &began, &x, &y, &z);
    return (uint64_t)began.dwHighDateTime << 32 | began.dwLowDateTime;
}

static void write_note(wchar_t letter, DWORD pid, HANDLE program, const wchar_t *name) {
    wchar_t path[MAX_PATH];
    FILE *f = NULL;
    if (!note_path(letter, L"drive", path) || _wfopen_s(&f, path, L"w, ccs=UTF-8")) return;
    fwprintf(f, L"%lu %llu %ls\n", pid, began_at(program), name);
    fclose(f);
}

// The program that supplies the drive, if VeinExplorer started it and it still operates.
static HANDLE open_note(wchar_t letter, wchar_t *name, size_t cap) {
    wchar_t path[MAX_PATH];
    FILE *f = NULL;
    DWORD pid = 0;
    unsigned long long began = 0;
    if (!note_path(letter, L"drive", path) || _wfopen_s(&f, path, L"r, ccs=UTF-8")) return NULL;
    int read = fwscanf_s(f, L"%lu %llu %[^\n]", &pid, &began, name, (unsigned)cap);
    fclose(f);
    HANDLE program = read == 3 ? OpenProcess(PROCESS_TERMINATE | PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, pid) : NULL;
    if (program && began_at(program) == began && WaitForSingleObject(program, 0) == WAIT_TIMEOUT) return program;
    if (program) CloseHandle(program);
    return NULL;
}

// Gives the name of a drive that VeinExplorer connected. Returns false for other drives.
bool mount_name(wchar_t letter, wchar_t *name, size_t cap) {
    HANDLE program = open_note(letter, name, cap);
    if (program) CloseHandle(program);
    return program != NULL;
}

// rclone sends each file before the program that writes it can close it, so this loses no data.
uint32_t mount_end(wchar_t letter) {
    wchar_t name[256], path[MAX_PATH];
    HANDLE program = open_note(letter, name, 256);
    if (!program) return blood_err(ERROR_NOT_CONNECTED);
    uint32_t err = TerminateProcess(program, 0) ? 0 : blood_err(GetLastError());
    if (!err) WaitForSingleObject(program, 5000);
    CloseHandle(program);
    if (!err && note_path(letter, L"drive", path)) DeleteFileW(path);
    if (!err && note_path(letter, L"log", path)) DeleteFileW(path);
    return err;
}

// ---- how to start it

// The environment variables of a new program: the variables of this program and some more. Options go
// here and not on the command line, because all programs on the computer can read a command line.
typedef struct Variables { wchar_t *text; size_t len; } Variables;

static void set(Variables *v, const wchar_t *name, const wchar_t *value) {
    size_t more = wcslen(name) + wcslen(value) + 2;
    wchar_t *text = realloc(v->text, (v->len + more + 1) * sizeof *text);
    if (!text) return;
    swprintf(text + v->len, more, L"%ls=%ls", name, value);
    v->text = text;
    v->len += more;
    v->text[v->len] = 0;
}

static Variables own_variables(void) {
    Variables v = {0};
    wchar_t *all = GetEnvironmentStringsW();
    for (wchar_t *at = all; at && *at; at += wcslen(at) + 1) v.len = (size_t)(at - all) + wcslen(at) + 1;
    v.text = malloc((v.len + 1) * sizeof *v.text);
    if (v.text) { memcpy(v.text, all, v.len * sizeof *v.text); v.text[v.len] = 0; } else v.len = 0;
    if (all) FreeEnvironmentStringsW(all);
    return v;
}

static void drop_variables(Variables *v) {
    if (v->text) SecureZeroMemory(v->text, v->len * sizeof *v->text);
    free(v->text);
}

// rclone accepts a password only in its own format, and rclone itself makes that format.
static bool veil(const wchar_t *rclone, const wchar_t *password, wchar_t *out, size_t cap) {
    char plain[1024] = {0}, veiled[2048] = {0};
    wchar_t command[MAX_PATH + 16];
    DWORD code = 1;
    swprintf(command, MAX_PATH + 16, L"\"%ls\" obscure -", rclone);
    bool ok = WideCharToMultiByte(CP_UTF8, 0, password, -1, plain, sizeof plain, NULL, NULL) && child_run(command, plain, veiled, sizeof veiled, &code) && !code;
    SecureZeroMemory(plain, sizeof plain);
    veiled[strcspn(veiled, "\r\n")] = 0;
    if (ok) swprintf(out, cap, L"%hs", veiled);
    return ok && out[0];
}

// The user's own key, for a server that does not ask for a password. The agent is first, because a
// key with its own password cannot be used without the agent.
static void set_key(Variables *v) {
    wchar_t command[MAX_PATH + 32], home[MAX_PATH] = {0}, key[MAX_PATH];
    char out[64];
    DWORD code = 1;
    GetSystemDirectoryW(home, MAX_PATH);
    swprintf(command, MAX_PATH + 32, L"\"%ls\\OpenSSH\\ssh-add.exe\" -l", home);
    if (child_run(command, NULL, out, sizeof out, &code) && !code) return;
    GetEnvironmentVariableW(L"USERPROFILE", home, MAX_PATH);
    static const wchar_t *const NAMES[] = {L"id_ed25519", L"id_ecdsa", L"id_rsa"};
    for (int i = 0; i < 3; i++) {
        swprintf(key, MAX_PATH, L"%ls\\.ssh\\%ls", home, NAMES[i]);
        if (is_file(key)) { set(v, L"RCLONE_SFTP_KEY_FILE", key); return; }
    }
}

// The rclone name of each type, in the order of `NET_`. A shared folder never gets here.
static const wchar_t *const BACKENDS[] = {L"", L"sftp", L"webdav", L"ftp"};
static const unsigned PORTS[] = {0, 22, 443, 21};

static unsigned port_of(const NetAsk *ask) { return ask->port ? ask->port : PORTS[ask->kind]; }

static void set_option(Variables *v, const wchar_t *backend, const wchar_t *name, const wchar_t *value) {
    wchar_t variable[64];
    swprintf(variable, 64, L"RCLONE_%ls_%ls", backend, name);
    if (value[0]) set(v, variable, value);
}

static void set_ssh(Variables *v, const NetAsk *ask, const wchar_t *veiled, const wchar_t *algorithms) {
    wchar_t home[MAX_PATH] = {0}, hosts[MAX_PATH], port[8];
    swprintf(port, 8, L"%u", port_of(ask));
    set_option(v, L"SFTP", L"HOST", ask->host);
    set_option(v, L"SFTP", L"PORT", port);
    set_option(v, L"SFTP", L"USER", ask->user);
    if (ask->key_file[0]) {
        set_option(v, L"SFTP", L"KEY_FILE", ask->key_file);
        set_option(v, L"SFTP", L"KEY_FILE_PASS", veiled);
    } else if (veiled[0]) set_option(v, L"SFTP", L"PASS", veiled);
    else set_key(v);
    GetEnvironmentVariableW(L"USERPROFILE", home, MAX_PATH);
    swprintf(hosts, MAX_PATH, L"%ls\\.ssh\\known_hosts", home);
    set_option(v, L"SFTP", L"KNOWN_HOSTS_FILE", hosts);
    set_option(v, L"SFTP", L"HOST_KEY_ALGORITHMS", algorithms);
    set_option(v, L"SFTP", L"SHELL_TYPE", L"none"); // runs no commands on the server, only asks for files
}

static void set_webdav(Variables *v, const NetAsk *ask, const wchar_t *veiled) {
    wchar_t url[320];
    swprintf(url, 320, wcschr(ask->host, L':') ? L"https://[%ls]:%u" : L"https://%ls:%u", ask->host, port_of(ask));
    set_option(v, L"WEBDAV", L"URL", url);
    set_option(v, L"WEBDAV", L"VENDOR", L"other");
    set_option(v, L"WEBDAV", L"USER", ask->user);
    set_option(v, L"WEBDAV", L"PASS", veiled);
}

static void set_ftp(Variables *v, const NetAsk *ask, const wchar_t *veiled) {
    wchar_t port[8];
    swprintf(port, 8, L"%u", port_of(ask));
    set_option(v, L"FTP", L"HOST", ask->host);
    set_option(v, L"FTP", L"PORT", port);
    // Without a user name, rclone would send the name of the Windows account.
    set_option(v, L"FTP", L"USER", ask->user[0] ? ask->user : L"anonymous");
    set_option(v, L"FTP", L"PASS", veiled);
}

static void set_mount(Variables *v, const wchar_t *log) {
    set(v, L"RCLONE_CONFIG", L"NUL"); // do not use the connections that the user keeps in rclone
    set(v, L"RCLONE_ASK_PASSWORD", L"false");
    set(v, L"RCLONE_LOG_FILE", log);
    set(v, L"RCLONE_CONTIMEOUT", L"10s");
    set(v, L"RCLONE_LOW_LEVEL_RETRIES", L"2");
    set(v, L"RCLONE_NETWORK_MODE", L"true");
    set(v, L"RCLONE_DIR_CACHE_TIME", L"10s");
    set(v, L"RCLONE_VFS_CACHE_MODE", L"writes");
    set(v, L"RCLONE_VFS_WRITE_BACK", L"0s"); // a copy is done only after the server has it
}

// The last message of rclone, which tells why it stopped.
static void last_words(const wchar_t *log, wchar_t *out, size_t cap) {
    char text[LOG_BYTES + 1] = {0};
    HANDLE h = CreateFileW(log, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) return;
    LARGE_INTEGER size = {0}, from = {0};
    DWORD got = 0;
    GetFileSizeEx(h, &size);
    if (size.QuadPart > LOG_BYTES) from.QuadPart = size.QuadPart - LOG_BYTES;
    SetFilePointerEx(h, from, NULL, FILE_BEGIN);
    ReadFile(h, text, LOG_BYTES, &got, NULL);
    CloseHandle(h);
    char *end = text + got;
    while (end > text && (end[-1] == '\n' || end[-1] == '\r')) *--end = 0;
    char *line = strrchr(text, '\n');
    MultiByteToWideChar(CP_UTF8, 0, line ? line + 1 : text, -1, out, (int)cap);
    out[cap - 1] = 0;
}

// Waits until the drive appears or the program ends.
static bool drive_appears(HANDLE program, wchar_t letter) {
    for (int waited = 0; waited < PATIENCE_MS; waited += STEP_MS) {
        if (GetLogicalDrives() >> (letter - L'A') & 1) return true;
        if (WaitForSingleObject(program, STEP_MS) == WAIT_OBJECT_0) return false;
    }
    return false;
}

static void start_mount(const NetAsk *ask, const wchar_t *rclone, Variables *v, wchar_t letter, const wchar_t *log, const wchar_t *user, NetAnswer *answer) {
    wchar_t command[2600], name[400];
    DWORD pid = 0;
    swprintf(name, 400, user[0] ? L"%ls@%ls" : L"%ls%ls", user, ask->host);
    swprintf(command, 2600, L"\"%ls\" mount \":%ls:%ls\" %lc:", rclone, BACKENDS[ask->kind], ask->path, letter);
    DeleteFileW(log);
    HANDLE program = child_start(command, v->text, &pid);
    if (!program) { answer->code = blood_err(GetLastError()); return; }
    if (drive_appears(program, letter)) {
        write_note(letter, pid, program, name);
        answer->outcome = NET_READY;
        swprintf(answer->text, NET_TEXT, L"%lc:\\", letter);
    } else {
        last_words(log, answer->text, NET_TEXT);
        TerminateProcess(program, 1);
        if (!answer->text[0]) answer->code = blood_err(WAIT_TIMEOUT);
    }
    CloseHandle(program);
}

// The password that the user typed, or the password that Windows keeps for this server, in the rclone format.
static bool ready_password(const NetAsk *ask, const wchar_t *rclone, wchar_t *veiled, size_t cap) {
    wchar_t password[512];
    wcscpy_s(password, 512, ask->password);
    if (!password[0]) credential_find(ask, password, 512);
    bool ok = !password[0] || veil(rclone, password, veiled, cap);
    SecureZeroMemory(password, sizeof password);
    return ok;
}

void mount_connect(const NetAsk *ask, NetAnswer *answer) {
    wchar_t rclone[MAX_PATH], log[MAX_PATH], algorithms[512] = L"", veiled[1024] = {0};
    if (!find_rclone(rclone)) { answer->code = blood_err(ERROR_FILE_NOT_FOUND); return; }
    if (!ask->letter || !note_path(ask->letter, L"log", log)) { answer->code = blood_err(ERROR_NO_MORE_DEVICES); return; }
    if (ask->key_file[0] && !is_file(ask->key_file)) { answer->code = blood_err(ERROR_FILE_NOT_FOUND); return; }
    if (ask->kind == NET_SSH && !host_trusted(ask, algorithms, 512, answer)) return;
    if (!ready_password(ask, rclone, veiled, 1024)) { answer->code = blood_err(ERROR_INVALID_PASSWORD); return; }
    Variables v = own_variables();
    set_mount(&v, log);
    if (ask->kind == NET_SSH) set_ssh(&v, ask, veiled, algorithms);
    else if (ask->kind == NET_DAV) set_webdav(&v, ask, veiled);
    else set_ftp(&v, ask, veiled);
    SecureZeroMemory(veiled, sizeof veiled);
    answer->text[0] = 0;
    start_mount(ask, rclone, &v, ask->letter, log, ask->user, answer);
    drop_variables(&v);
}
