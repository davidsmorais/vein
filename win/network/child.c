// Runs the programs that make the connections, without a window of their own.
#include "network.h"

static HANDLE nothing(DWORD access) {
    SECURITY_ATTRIBUTES shared = {sizeof shared, NULL, TRUE};
    return CreateFileW(L"NUL", access, FILE_SHARE_READ | FILE_SHARE_WRITE, &shared, OPEN_EXISTING, 0, NULL);
}

// A pipe. The other program gets only its own end.
static bool pipe_to_child(HANDLE *read, HANDLE *write, HANDLE *ours) {
    SECURITY_ATTRIBUTES shared = {sizeof shared, NULL, TRUE};
    return CreatePipe(read, write, &shared, 0) && SetHandleInformation(*ours, HANDLE_FLAG_INHERIT, 0);
}

static size_t read_all(HANDLE from, char *out, size_t cap) {
    size_t len = 0;
    DWORD got = 0;
    while (len + 1 < cap && ReadFile(from, out + len, (DWORD)(cap - 1 - len), &got, NULL) && got) len += got;
    out[len] = 0;
    return len;
}

// Runs a program to its end, with `input` as its input, and keeps the first part of its output.
bool child_run(wchar_t *command, const char *input, char *out, size_t cap, DWORD *code) {
    HANDLE in_read = NULL, in_write = NULL, out_read = NULL, out_write = NULL;
    PROCESS_INFORMATION child = {0};
    bool ok = pipe_to_child(&in_read, &in_write, &in_write) && pipe_to_child(&out_read, &out_write, &out_read);
    HANDLE quiet = nothing(GENERIC_WRITE);
    if (ok) {
        STARTUPINFOW how = {.cb = sizeof how, .dwFlags = STARTF_USESTDHANDLES, .hStdInput = in_read, .hStdOutput = out_write, .hStdError = quiet};
        ok = CreateProcessW(NULL, command, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &how, &child);
    }
    // The read would never end if this process kept an end of the pipe that can still write.
    if (in_read) CloseHandle(in_read);
    if (out_write) CloseHandle(out_write);
    CloseHandle(quiet);
    DWORD sent;
    if (ok && input) WriteFile(in_write, input, (DWORD)strlen(input), &sent, NULL);
    if (in_write) CloseHandle(in_write);
    if (ok) {
        read_all(out_read, out, cap);
        WaitForSingleObject(child.hProcess, INFINITE);
        GetExitCodeProcess(child.hProcess, code);
        CloseHandle(child.hThread);
        CloseHandle(child.hProcess);
    }
    if (out_read) CloseHandle(out_read);
    return ok;
}

// Starts a program that continues after this one ends. Returns NULL if it does not start.
HANDLE child_start(wchar_t *command, wchar_t *environment, DWORD *pid) {
    STARTUPINFOW how = {.cb = sizeof how};
    PROCESS_INFORMATION child;
    if (!CreateProcessW(NULL, command, NULL, NULL, FALSE, CREATE_NO_WINDOW | CREATE_NEW_PROCESS_GROUP | CREATE_UNICODE_ENVIRONMENT, environment, NULL, &how, &child)) return NULL;
    CloseHandle(child.hThread);
    *pid = child.dwProcessId;
    return child.hProcess;
}
