// Shared folders of other computers, which Windows connects by itself and asks a password for.
#include "network.h"
#include <winnetwk.h>
#include <winsvc.h>
#include <stdio.h>

#define CLOSE_TRIES 5
#define CLOSE_STEP_MS 200

// Whether the service behind shared folders is running.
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
    wchar_t local[] = L"?:", remote[1300];
    if (!free_letter(local)) { answer->code = blood_err(ERROR_NO_MORE_DEVICES); return; }
    swprintf(remote, 1300, L"\\\\%ls\\%ls", ask->host, ask->path);
    NETRESOURCEW share = {.dwType = RESOURCETYPE_DISK, .lpLocalName = local, .lpRemoteName = remote};
    // Windows brings the drive back at the next sign-in, as it does for those it connects itself.
    DWORD err = WNetAddConnection3W(g_hwnd, &share, NULL, ask->user[0] ? ask->user : NULL, CONNECT_INTERACTIVE | CONNECT_UPDATE_PROFILE);
    if (err == ERROR_CANCELLED) { answer->outcome = NET_STOPPED; return; }
    if (err) { answer->code = blood_err(err); return; }
    answer->outcome = NET_READY;
    swprintf(answer->text, NET_TEXT, L"%ls\\", local);
}

uint32_t share_end(wchar_t letter) {
    wchar_t local[] = {letter, L':', 0};
    DWORD err = ERROR_OPEN_FILES;
    // The folders this window was showing take a moment to close.
    for (int i = 0; i < CLOSE_TRIES && (err == ERROR_OPEN_FILES || err == ERROR_DEVICE_IN_USE); i++) {
        if (i) Sleep(CLOSE_STEP_MS);
        err = WNetCancelConnection2W(local, CONNECT_UPDATE_PROFILE, FALSE);
    }
    if (err == ERROR_OPEN_FILES || err == ERROR_DEVICE_IN_USE) {
        // Another program is in there, so Windows asks whether to go on all the same.
        DISCDLGSTRUCTW question = {.cbStructure = sizeof question, .hwndOwner = g_hwnd, .lpLocalName = local, .dwFlags = DISC_UPDATE_PROFILE};
        err = WNetDisconnectDialog1W(&question);
        if (err == (DWORD)-1) err = ERROR_CANCELLED;
    }
    return err ? blood_err(err) : 0;
}
