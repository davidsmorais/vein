// Shared folders of other computers. Windows itself connects them and asks for their password.
#include "network.h"
#include <winnetwk.h>
#include <winsvc.h>
#include <stdio.h>
#include <stdlib.h>

#define CLOSE_TRIES 5
#define CLOSE_STEP_MS 200

// True if the Windows service for shared folders operates.
bool shares_here(void) {
    SC_HANDLE manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT);
    SC_HANDLE service = manager ? OpenServiceW(manager, L"LanmanWorkstation", SERVICE_QUERY_STATUS) : NULL;
    SERVICE_STATUS status = {0};
    bool runs = service && QueryServiceStatus(service, &status) && status.dwCurrentState == SERVICE_RUNNING;
    if (service) CloseServiceHandle(service);
    if (manager) CloseServiceHandle(manager);
    return runs;
}

void share_connect(const NetAsk *ask, NetAnswer *answer) {
    wchar_t local[] = {ask->letter, L':', 0}, remote[1300];
    swprintf(remote, 1300, L"\\\\%ls\\%ls", ask->host, ask->path);
    for (wchar_t *p = remote; *p; p++) if (*p == L'/') *p = L'\\';
    NETRESOURCEW share = {.dwType = RESOURCETYPE_DISK, .lpLocalName = ask->letter ? local : NULL, .lpRemoteName = remote};
    // Windows asks the user for missing data. After the user types a password, the code does
    // not let Windows ask, because our dialog itself tells that the password was wrong.
    DWORD flags = ask->password[0] ? 0 : CONNECT_INTERACTIVE;
    // Windows also connects the drive again at the next sign-in, as it does for the drives that it connects itself.
    if (ask->letter) flags |= CONNECT_UPDATE_PROFILE;
    DWORD err = WNetAddConnection3W(g_hwnd, &share, ask->password[0] ? ask->password : NULL, ask->user[0] ? ask->user : NULL, flags);
    if (err == ERROR_CANCELLED) { answer->outcome = NET_STOPPED; return; }
    if (err) { answer->code = blood_err(err); return; }
    answer->outcome = NET_READY;
    if (ask->letter) swprintf(answer->text, NET_TEXT, L"%ls\\", local); else wcscpy_s(answer->text, NET_TEXT, remote);
}

// The Windows dialog to connect a shared folder. Returns the root of the new drive, or an empty blob.
uint64_t vein_net_dialog(void) {
    NETRESOURCEW share = {.dwType = RESOURCETYPE_DISK};
    CONNECTDLGSTRUCTW how = {.cbStructure = sizeof how, .hwndOwner = g_hwnd, .lpConnRes = &share, .dwFlags = CONNDLG_PERSIST};
    Blob *b = blob_new();
    if (b && WNetConnectionDialog1W(&how) == NO_ERROR && how.dwDevNum) {
        wchar_t root[] = {(wchar_t)(L'A' + how.dwDevNum - 1), L':', L'\\', 0};
        blob_put_wide(b, root);
    }
    return (uint64_t)(uintptr_t)b;
}

static void put_letterless(Blob *b, const wchar_t *remote) {
    uint64_t unknown = 0, kind = DRIVE_NETWORK | DRIVE_CONNECTED | DRIVE_NO_BIN;
    const wchar_t *last = wcsrchr(remote, L'\\');
    blob_put(b, &unknown, 8);
    blob_put(b, &unknown, 8);
    blob_put(b, &kind, 8);
    blob_put_wide(b, remote);
    blob_put_wide(b, last ? last + 1 : remote);
}

// Adds the connected folders that have no drive letter to the records of `vein_drives`.
void share_list(Blob *b) {
    HANDLE all;
    DWORD size = 16384;
    NETRESOURCEW *found = malloc(size);
    if (!found || WNetOpenEnumW(RESOURCE_CONNECTED, RESOURCETYPE_DISK, 0, NULL, &all) != NO_ERROR) { free(found); return; }
    for (;;) {
        DWORD count = (DWORD)-1, bytes = size;
        if (WNetEnumResourceW(all, &count, found, &bytes) != NO_ERROR) break;
        for (DWORD i = 0; i < count; i++) {
            bool lettered = found[i].lpLocalName && found[i].lpLocalName[0];
            if (!lettered && found[i].lpRemoteName && !wcsncmp(found[i].lpRemoteName, L"\\\\", 2)) put_letterless(b, found[i].lpRemoteName);
        }
    }
    WNetCloseEnum(all);
    free(found);
}

// `name` is a drive such as `Z:`, or the address of a folder without a drive.
uint32_t share_end(const wchar_t *name) {
    wchar_t local[1300];
    wcsncpy_s(local, 1300, name, _TRUNCATE);
    DWORD err = ERROR_OPEN_FILES;
    // The folders that this window showed take a moment to close.
    for (int i = 0; i < CLOSE_TRIES && (err == ERROR_OPEN_FILES || err == ERROR_DEVICE_IN_USE); i++) {
        if (i) Sleep(CLOSE_STEP_MS);
        err = WNetCancelConnection2W(local, CONNECT_UPDATE_PROFILE, FALSE);
    }
    if (err == ERROR_OPEN_FILES || err == ERROR_DEVICE_IN_USE) {
        // Another program uses the drive, so Windows asks the user if it must continue.
        DISCDLGSTRUCTW question = {.cbStructure = sizeof question, .hwndOwner = g_hwnd, .lpLocalName = local, .dwFlags = DISC_UPDATE_PROFILE};
        err = WNetDisconnectDialog1W(&question);
        if (err == (DWORD)-1) err = ERROR_CANCELLED;
    }
    return err ? blood_err(err) : 0;
}
