// The question for a user name and a password, which Windows itself asks so that what is typed
// never passes through the window.
#include "network.h"
#include <wincred.h>
#include <ole2.h>
#include <stdlib.h>

// The user name in the form that Windows fills its question in with.
static void *known_user(const wchar_t *user, DWORD *size) {
    wchar_t name[128], none[] = L"";
    wcscpy_s(name, 128, user);
    *size = 0;
    CredPackAuthenticationBufferW(0, name, none, NULL, size);
    void *packed = *size ? malloc(*size) : NULL;
    if (packed && CredPackAuthenticationBufferW(0, name, none, packed, size)) return packed;
    free(packed);
    *size = 0;
    return NULL;
}

// False when the user gave up. `user` keeps its name if the answer has none.
bool ask_password(const NetAsk *ask, wchar_t *user, DWORD users, wchar_t *password, DWORD passwords) {
    CREDUI_INFOW look = {.cbSize = sizeof look, .hwndParent = g_hwnd, .pszMessageText = ask->message, .pszCaptionText = ask->title};
    ULONG package = 0, size = 0;
    DWORD known = 0;
    void *before = ask->user[0] ? known_user(ask->user, &known) : NULL, *given = NULL;
    DWORD err = CredUIPromptForWindowsCredentialsW(&look, 0, &package, before, known, &given, &size, NULL, CREDUIWIN_GENERIC);
    free(before);
    if (err) return false;
    wchar_t name[256] = {0}, domain[256] = {0};
    DWORD names = 256, domains = 256;
    bool ok = CredUnPackAuthenticationBufferW(0, given, size, name, &names, domain, &domains, password, &passwords);
    SecureZeroMemory(given, size);
    CoTaskMemFree(given);
    if (ok && name[0]) wcsncpy_s(user, users, name, _TRUNCATE);
    return ok;
}
