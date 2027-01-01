// What the user set up in File Explorer: the pinned folders and the settings that this program also has.
// This code only reads. It changes nothing in Windows.
#include "../core/vein_win.h"
#include <ole2.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <propsys.h>

// The Home page of File Explorer, which contains the pinned folders.
#define QUICK_ACCESS L"shell:::{679f85cb-0220-4080-b29b-5540cc05aab6}"
#define EXPLORER_KEY L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer"

static void put_text(Blob *b, const char *text) { blob_put(b, text, strlen(text) + 1); }

static void put_option(Blob *b, const char *key, bool on) {
    put_text(b, "option");
    blob_put(b, key, strlen(key));
    put_text(b, on ? "=on" : "=off");
}

static bool registry_switch(const wchar_t *key, const wchar_t *name, bool usual) {
    DWORD value = 0, size = sizeof value;
    if (RegGetValueW(HKEY_CURRENT_USER, key, name, RRF_RT_REG_DWORD, NULL, &value, &size)) return usual;
    return value != 0;
}

static void put_options(Blob *b) {
    SHELLSTATEW state = {0};
    SHGetSetSettings(&state, SSF_SHOWALLOBJECTS | SSF_NOCONFIRMRECYCLE, FALSE);
    put_option(b, "hidden-files", state.fShowAllObjects);
    put_option(b, "ask-bin", !state.fNoConfirmRecycle);
    put_option(b, "follow-folder", registry_switch(EXPLORER_KEY L"\\Advanced", L"NavPaneExpandToCurrentFolder", false));
    put_option(b, "home-recent", registry_switch(EXPLORER_KEY, L"ShowFrequent", true));
}

// A compressed folder is also a folder for the shell, but it is a stream. Quick access also contains files.
static bool is_pinned_folder(IShellItem2 *item, const PROPERTYKEY *pinned) {
    SFGAOF kind = 0;
    BOOL on = FALSE;
    if (FAILED(IShellItem2_GetAttributes(item, SFGAO_FOLDER | SFGAO_STREAM | SFGAO_FILESYSTEM, &kind))) return false;
    if (kind != (SFGAO_FOLDER | SFGAO_FILESYSTEM)) return false;
    return SUCCEEDED(IShellItem2_GetBool(item, pinned, &on)) && on;
}

static void put_folder(Blob *b, IShellItem2 *item) {
    wchar_t *path = NULL;
    if (FAILED(IShellItem2_GetDisplayName(item, SIGDN_FILESYSPATH, &path))) return;
    put_text(b, "folder");
    blob_put_wide(b, path);
    CoTaskMemFree(path);
}

static void put_pinned_folders(Blob *b) {
    PROPERTYKEY pinned;
    IShellItem *home = NULL;
    IEnumShellItems *all = NULL;
    if (FAILED(PSGetPropertyKeyFromName(L"System.Home.IsPinned", &pinned))) return;
    if (FAILED(SHCreateItemFromParsingName(QUICK_ACCESS, NULL, &IID_IShellItem, (void **)&home))) return;
    if (SUCCEEDED(IShellItem_BindToHandler(home, NULL, &BHID_EnumItems, &IID_IEnumShellItems, (void **)&all))) {
        for (IShellItem *one = NULL; IEnumShellItems_Next(all, 1, &one, NULL) == S_OK; IShellItem_Release(one)) {
            IShellItem2 *item = NULL;
            if (FAILED(IShellItem_QueryInterface(one, &IID_IShellItem2, (void **)&item))) continue;
            if (is_pinned_folder(item, &pinned)) put_folder(b, item);
            IShellItem2_Release(item);
        }
        IEnumShellItems_Release(all);
    }
    IShellItem_Release(home);
}

// Pairs of a kind NUL and a value NUL. See `read_setup` in src/system_import/setup.blood.
uint64_t vein_system_setup(void) {
    Blob *b = blob_new();
    if (!b) return 0;
    HRESULT init = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    put_pinned_folders(b);
    put_options(b);
    if (SUCCEEDED(init)) CoUninitialize();
    return (uint64_t)(uintptr_t)b;
}
