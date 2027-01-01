// The passwords that Windows keeps for servers, when the user asks for it. No other code here stores them.
#include "network.h"
#include <wincred.h>
#include <stdio.h>

#define TARGET 512

// Marks the passwords that VeinExplorer saved. Thus, the code never removes a password that the user saved in a different way.
static wchar_t g_comment[] = L"VeinExplorer";

// Windows itself finds the password of a shared folder, with the name of the server.
static DWORD target_of(const NetAsk *ask, wchar_t out[TARGET]) {
    static const wchar_t *const SCHEMES[] = {L"smb", L"sftp", L"https", L"ftp"};
    if (ask->kind == NET_SHARE) { wcscpy_s(out, TARGET, ask->host); return CRED_TYPE_DOMAIN_PASSWORD; }
    swprintf(out, TARGET, L"VeinExplorer:%ls://%ls@%ls:%u", SCHEMES[ask->kind], ask->user, ask->host, ask->port);
    return CRED_TYPE_GENERIC;
}

void credential_find(const NetAsk *ask, wchar_t *password, size_t cap) {
    wchar_t target[TARGET];
    CREDENTIALW *kept = NULL;
    DWORD type = target_of(ask, target);
    if (type != CRED_TYPE_GENERIC || !CredReadW(target, type, 0, &kept)) return;
    wcsncpy_s(password, cap, (const wchar_t *)kept->CredentialBlob, kept->CredentialBlobSize / sizeof(wchar_t));
    SecureZeroMemory(kept->CredentialBlob, kept->CredentialBlobSize);
    CredFree(kept);
}

uint32_t credential_keep(const NetAsk *ask, const wchar_t *password) {
    wchar_t target[TARGET], user[128];
    wcscpy_s(user, 128, ask->user);
    CREDENTIALW kept = {.TargetName = target, .Comment = g_comment, .UserName = user, .Persist = CRED_PERSIST_LOCAL_MACHINE,
                        .CredentialBlob = (LPBYTE)password, .CredentialBlobSize = (DWORD)(wcslen(password) * sizeof(wchar_t))};
    kept.Type = target_of(ask, target);
    return CredWriteW(&kept, 0) ? 0 : blood_err(GetLastError());
}

void credential_forget(const NetAsk *ask) {
    wchar_t target[TARGET];
    CREDENTIALW *kept = NULL;
    DWORD type = target_of(ask, target);
    if (!CredReadW(target, type, 0, &kept)) return;
    if (kept->Comment && !wcscmp(kept->Comment, g_comment)) CredDeleteW(target, type, 0);
    CredFree(kept);
}
