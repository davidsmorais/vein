// Gives files to a program that the user selects: starts the program, or sends it a message through a pipe.
#include "../core/vein_win.h"
#include <shlwapi.h>
#include <stdlib.h>
#include <string.h>

#define SCRIPT 9004u // ERR_SCRIPT in errors.blood
#define PIPE_WAIT_MS 300

// If the program name has no folder, the function looks in the places where Windows looks for programs.
static uint32_t find_program(const wchar_t *name, wchar_t *out) {
    DWORD n = wcspbrk(name, L"\\/") ? GetFullPathNameW(name, MAX_PATH, out, NULL) : SearchPathW(NULL, name, L".exe", MAX_PATH, out, NULL);
    if (!n) return blood_err(GetLastError());
    if (n >= MAX_PATH) return blood_err(ERROR_FILENAME_EXCED_RANGE);
    // cmd.exe runs these files and reads the file names as commands.
    const wchar_t *ending = PathFindExtensionW(out);
    return !_wcsicmp(ending, L".bat") || !_wcsicmp(ending, L".cmd") ? SCRIPT : 0;
}

// Adds one argument in the format that programs use to divide a command line. Backslashes count only
// before a quote. `line` has room for two times the word and four characters.
static void add_argument(wchar_t *line, const wchar_t *word) {
    wchar_t *to = line + wcslen(line);
    if (to != line) *to++ = L' ';
    *to++ = L'"';
    size_t slashes = 0;
    for (const wchar_t *p = word;; p++) {
        if (*p == L'\\') { slashes++; continue; }
        size_t want = *p == L'"' ? 2 * slashes + 1 : *p ? slashes : 2 * slashes;
        while (want--) *to++ = L'\\';
        slashes = 0;
        if (!*p) break;
        *to++ = *p;
    }
    *to++ = L'"';
    *to = 0;
}

// Starts a program. `command` is its name and its arguments, with a NUL after each one.
uint32_t vein_launch(const uint8_t *command, size_t n) {
    wchar_t program[MAX_PATH];
    // Each word becomes two times as long at most, and adds two quotes, a space and a NUL.
    wchar_t *line = calloc(4 * n + MAX_PATH + 8, sizeof *line);
    uint32_t err = line ? 0 : blood_err(ERROR_NOT_ENOUGH_MEMORY);
    for (size_t i = 0; !err && i < n;) {
        size_t len = strnlen((const char *)command + i, n - i);
        wchar_t *word = widen(command + i, len);
        if (!word) err = blood_err(ERROR_INVALID_NAME);
        else if (i == 0) {
            err = find_program(word, program);
            if (!err) add_argument(line, program);
        } else add_argument(line, word);
        free(word);
        i += len + 1;
    }
    STARTUPINFOW how = {.cb = sizeof how};
    PROCESS_INFORMATION child;
    if (!err && !CreateProcessW(program, line, NULL, NULL, FALSE, 0, NULL, NULL, &how, &child)) err = blood_err(GetLastError());
    else if (!err) {
        // A program that a window starts can come to the front.
        AllowSetForegroundWindow(child.dwProcessId);
        CloseHandle(child.hThread);
        CloseHandle(child.hProcess);
    }
    free(line);
    return err;
}

// Sends one message to a pipe of this computer. Fails immediately when no program listens.
uint32_t vein_pipe_send(const uint8_t *pipe, size_t pn, const uint8_t *text, size_t tn) {
    wchar_t *name = widen(pipe, pn);
    uint32_t err = name && !_wcsnicmp(name, L"\\\\.\\pipe\\", 9) ? 0 : blood_err(ERROR_INVALID_NAME);
    if (!err && !WaitNamedPipeW(name, PIPE_WAIT_MS)) err = blood_err(GetLastError());
    HANDLE h = err ? INVALID_HANDLE_VALUE : CreateFileW(name, GENERIC_WRITE, 0, NULL, OPEN_EXISTING, SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, NULL);
    if (!err && h == INVALID_HANDLE_VALUE) err = blood_err(GetLastError());
    DWORD sent = 0;
    if (!err && (!WriteFile(h, text, (DWORD)tn, &sent, NULL) || sent != tn)) err = blood_err(GetLastError());
    if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
    free(name);
    return err;
}
