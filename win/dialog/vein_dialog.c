// Replaces the Windows Open and Save dialogs in other programs. Windows loads this DLL when a program asks
// for CLSID_FileOpenDialog or CLSID_FileSaveDialog and the user set that option to on.
//
// Each object here wraps the real dialog and gives all the settings to it. Thus, when VeinExplorer cannot
// do the task (custom controls, a program that is missing or crashed), the real dialog opens.
#include <windows.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define SETTINGS L"Software\\VeinExplorer"
#define FOLDERS SETTINGS L"\\Folders"
#define MAX_SINKS 8

// The exit codes of the picker. They must be the same as in `src/picker/state.blood`.
#define PICK_DONE 0
#define PICK_CANCELLED 1

static volatile LONG g_objects;

// ---------------------------------------------------------------- text

typedef struct Text { char *p; size_t len, cap; } Text;

static bool text_put(Text *t, const void *src, size_t n) {
    if (t->len + n > t->cap) {
        size_t cap = t->cap ? t->cap : 1024;
        while (cap < t->len + n) cap *= 2;
        char *p = realloc(t->p, cap);
        if (!p) return false;
        t->p = p;
        t->cap = cap;
    }
    memcpy(t->p + t->len, src, n);
    t->len += n;
    return true;
}

// Adds `w` as UTF-8 with its NUL, which separates it from the next text.
static bool text_wide(Text *t, const wchar_t *w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w ? w : L"", -1, NULL, 0, NULL, NULL);
    char *tmp = n > 0 ? malloc((size_t)n) : NULL;
    if (!tmp) return false;
    WideCharToMultiByte(CP_UTF8, 0, w ? w : L"", -1, tmp, n, NULL, NULL);
    bool ok = text_put(t, tmp, (size_t)n);
    free(tmp);
    return ok;
}

static bool text_num(Text *t, uint64_t v) {
    wchar_t s[24];
    swprintf_s(s, 24, L"%llu", (unsigned long long)v);
    return text_wide(t, s);
}

static void swap_str(wchar_t **slot, const wchar_t *w) {
    free(*slot);
    *slot = w ? _wcsdup(w) : NULL;
}

// ---------------------------------------------------------------- the dialog

typedef struct Dialog {
    IFileOpenDialogVtbl *v;
    LONG refs;
    // For a Save dialog, this is an IFileSaveDialog. The two interfaces are the same up to
    // `SetFilter`, and only the Open or Save table below calls the functions after it.
    IFileOpenDialog *real;
    bool save;
    // The program asked for controls or interfaces that only the real dialog can show.
    bool custom;
    // True when the results below are the answer. If not, the results of the real dialog are the answer.
    bool ours;
    IShellItemArray *items;
    wchar_t *title, *ok, *folder, *fallback, *ext;
    wchar_t **filters; // name, pattern, name, pattern
    UINT filter_count, filter;
    IFileDialogEvents *sinks[MAX_SINKS];
    DWORD cookies[MAX_SINKS];
    HANDLE child;
    HRESULT closed;
} Dialog;

#define SELF Dialog *d = (Dialog *)self

static wchar_t *item_path(IShellItem *it) {
    PWSTR w = NULL;
    wchar_t *out = NULL;
    if (it && SUCCEEDED(IShellItem_GetDisplayName(it, SIGDN_FILESYSPATH, &w))) out = _wcsdup(w);
    CoTaskMemFree(w);
    return out;
}

static void drop_filters(Dialog *d) {
    for (UINT i = 0; i < d->filter_count * 2; i++) free(d->filters[i]);
    free(d->filters);
    d->filters = NULL;
    d->filter_count = 0;
}

static void drop_items(Dialog *d) {
    if (d->items) IShellItemArray_Release(d->items);
    d->items = NULL;
    d->ours = false;
}

static HRESULT STDMETHODCALLTYPE d_qi(IFileOpenDialog *self, REFIID id, void **out) {
    SELF;
    if (!out) return E_POINTER;
    if (IsEqualIID(id, &IID_IUnknown) || IsEqualIID(id, &IID_IModalWindow) || IsEqualIID(id, &IID_IFileDialog) || IsEqualIID(id, d->save ? &IID_IFileSaveDialog : &IID_IFileOpenDialog)) {
        *out = self;
        InterlockedIncrement(&d->refs);
        return S_OK;
    }
    if (IsEqualIID(id, &IID_IFileDialogCustomize)) d->custom = true;
    return IFileOpenDialog_QueryInterface(d->real, id, out);
}

static ULONG STDMETHODCALLTYPE d_addref(IFileOpenDialog *self) { SELF; return (ULONG)InterlockedIncrement(&d->refs); }

static ULONG STDMETHODCALLTYPE d_release(IFileOpenDialog *self) {
    SELF;
    LONG n = InterlockedDecrement(&d->refs);
    if (n) return (ULONG)n;
    drop_items(d);
    drop_filters(d);
    for (int i = 0; i < MAX_SINKS; i++) if (d->sinks[i]) IFileDialogEvents_Release(d->sinks[i]);
    IFileOpenDialog_Release(d->real);
    free(d->title);
    free(d->ok);
    free(d->folder);
    free(d->fallback);
    free(d->ext);
    free(d);
    InterlockedDecrement(&g_objects);
    return 0;
}

// ---------------------------------------------------------------- how to run the picker

static wchar_t *setting(const wchar_t *key, const wchar_t *name) {
    DWORD size = 0;
    if (RegGetValueW(HKEY_CURRENT_USER, key, name, RRF_RT_REG_SZ, NULL, NULL, &size) != ERROR_SUCCESS) return NULL;
    wchar_t *w = calloc(size / sizeof(wchar_t) + 1, sizeof(wchar_t));
    if (w && RegGetValueW(HKEY_CURRENT_USER, key, name, RRF_RT_REG_SZ, NULL, w, &size) != ERROR_SUCCESS) { free(w); w = NULL; }
    return w;
}

// The program that asks, such as `chrome.exe`. Each program gets its own last folder.
static const wchar_t *program_name(void) {
    static wchar_t path[MAX_PATH];
    if (!path[0] && !GetModuleFileNameW(NULL, path, MAX_PATH)) return L"";
    return PathFindFileNameW(path);
}

static wchar_t *start_folder(Dialog *d) {
    if (d->folder) return _wcsdup(d->folder);
    wchar_t *last = setting(FOLDERS, program_name());
    if (last && PathIsDirectoryW(last)) return last;
    free(last);
    return d->fallback ? _wcsdup(d->fallback) : NULL;
}

static bool request(Dialog *d, HWND owner, FILEOPENDIALOGOPTIONS opts, Text *t) {
    wchar_t *folder = start_folder(d);
    PWSTR name = NULL;
    IFileOpenDialog_GetFileName(d->real, &name);
    // Version 2 is a Save dialog, and adds the extension. A program that knows only version 1 refuses it.
    bool ok = text_wide(t, d->save ? L"2" : L"1") && text_num(t, (uint64_t)(uintptr_t)owner) && text_num(t, opts) &&
              text_wide(t, d->title) && text_wide(t, d->ok) && text_wide(t, folder) && text_wide(t, name) &&
              text_num(t, d->filter ? d->filter - 1 : 0) && (!d->save || text_wide(t, d->ext));
    for (UINT i = 0; ok && i < d->filter_count * 2; i++) ok = text_wide(t, d->filters[i]);
    CoTaskMemFree(name);
    free(folder);
    return ok;
}

// Reads the data that the picker wrote, so that the picker never waits for room in the pipe.
static void drain(HANDLE pipe, Text *t) {
    DWORD ready = 0;
    while (PeekNamedPipe(pipe, NULL, 0, NULL, &ready, NULL) && ready) {
        char buf[4096];
        DWORD got = 0;
        if (!ReadFile(pipe, buf, min(ready, sizeof buf), &got, NULL) || !got) return;
        if (!text_put(t, buf, got)) return;
    }
}

// Lets the windows of this program answer messages until the picker ends.
static void wait_modal(HANDLE child, HANDLE pipe, Text *t) {
    for (;;) {
        DWORD r = MsgWaitForMultipleObjectsEx(1, &child, 100, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        drain(pipe, t);
        if (r == WAIT_OBJECT_0 || r == WAIT_FAILED) return;
        MSG m;
        while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) {
            if (m.message == WM_QUIT) {
                PostQuitMessage((int)m.wParam);
                TerminateProcess(child, PICK_CANCELLED);
                WaitForSingleObject(child, 2000);
                return;
            }
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
    }
}

// Runs `VeinExplorer.exe --pick`. Returns false when it did not start.
static bool run_picker(Dialog *d, HWND owner, const Text *ask, Text *answer, DWORD *code) {
    wchar_t *exe = setting(SETTINGS, L"Exe");
    if (!exe || !PathFileExistsW(exe)) { free(exe); return false; }
    size_t cap = wcslen(exe) + 16;
    wchar_t *cmd = calloc(cap, sizeof(wchar_t));
    HANDLE in_r = NULL, in_w = NULL, out_r = NULL, out_w = NULL;
    SECURITY_ATTRIBUTES sa = {sizeof sa, NULL, TRUE};
    bool ok = cmd && ask->len < 1 << 20 && CreatePipe(&in_r, &in_w, &sa, 1 << 20) && CreatePipe(&out_r, &out_w, &sa, 1 << 16);
    PROCESS_INFORMATION pi = {0};
    HANDLE job = NULL;
    LPPROC_THREAD_ATTRIBUTE_LIST list = NULL;
    if (ok) {
        SetHandleInformation(in_w, HANDLE_FLAG_INHERIT, 0);
        SetHandleInformation(out_r, HANDLE_FLAG_INHERIT, 0);
        swprintf_s(cmd, cap, L"\"%ls\" --pick", exe);
        // The picker gets only these two handles, not all the handles that this program has open.
        HANDLE share[] = {in_r, out_w};
        SIZE_T size = 0;
        InitializeProcThreadAttributeList(NULL, 1, 0, &size);
        list = malloc(size);
        ok = list && InitializeProcThreadAttributeList(list, 1, 0, &size);
        if (!ok) { free(list); list = NULL; }
        STARTUPINFOEXW si = {.StartupInfo = {.cb = sizeof si, .dwFlags = STARTF_USESTDHANDLES, .hStdInput = in_r, .hStdOutput = out_w}, .lpAttributeList = list};
        ok = ok && UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, share, sizeof share, NULL, NULL) &&
             CreateProcessW(exe, cmd, NULL, NULL, TRUE, EXTENDED_STARTUPINFO_PRESENT | CREATE_SUSPENDED, NULL, NULL, &si.StartupInfo, &pi);
        if (list) DeleteProcThreadAttributeList(list);
        free(list);
    }
    if (in_r) CloseHandle(in_r);
    if (out_w) CloseHandle(out_w);
    if (ok) {
        // The picker ends with this program, even if this program crashes.
        job = CreateJobObjectW(NULL, NULL);
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION lim = {.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_SILENT_BREAKAWAY_OK};
        if (job) {
            SetInformationJobObject(job, JobObjectExtendedLimitInformation, &lim, sizeof lim);
            AssignProcessToJobObject(job, pi.hProcess);
        }
        AllowSetForegroundWindow(pi.dwProcessId);
        ResumeThread(pi.hThread);
        DWORD wrote = 0;
        WriteFile(in_w, ask->p, (DWORD)ask->len, &wrote, NULL);
        CloseHandle(in_w);
        in_w = NULL;
        bool block = owner && IsWindowEnabled(owner);
        if (block) EnableWindow(owner, FALSE);
        d->child = pi.hProcess;
        wait_modal(pi.hProcess, out_r, answer);
        d->child = NULL;
        if (block) {
            EnableWindow(owner, TRUE);
            SetForegroundWindow(owner);
        }
        if (!GetExitCodeProcess(pi.hProcess, code) || *code == STILL_ACTIVE) *code = PICK_CANCELLED;
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        if (job) CloseHandle(job);
    }
    if (in_w) CloseHandle(in_w);
    if (out_r) CloseHandle(out_r);
    free(cmd);
    free(exe);
    return ok;
}

// Finds a file. A file that the user will save can be absent, so the code only makes a description of it.
static bool find_item(const Dialog *d, const wchar_t *path, PIDLIST_ABSOLUTE *id) {
    if (SUCCEEDED(SHParseDisplayName(path, NULL, id, 0, NULL))) return true;
    *id = d->save ? SHSimpleIDListFromPath(path) : NULL;
    return *id != NULL;
}

// Changes the answer of the picker into shell items. The answer is the number of the filter and then the paths.
static bool take_answer(Dialog *d, const Text *t) {
    PIDLIST_ABSOLUTE *ids = NULL;
    UINT count = 0, cap = 0;
    bool first = true, ok = true;
    for (size_t i = 0; ok && i < t->len;) {
        size_t n = strnlen(t->p + i, t->len - i);
        if (n == t->len - i) { ok = false; break; } // incomplete text
        int wn = MultiByteToWideChar(CP_UTF8, 0, t->p + i, -1, NULL, 0);
        wchar_t *w = calloc((size_t)wn + 1, sizeof(wchar_t));
        if (!w) { ok = false; break; }
        MultiByteToWideChar(CP_UTF8, 0, t->p + i, -1, w, wn);
        i += n + 1;
        if (first) {
            if (d->filter_count) d->filter = (UINT)_wtoi(w) + 1;
            first = false;
        } else {
            if (count == cap) {
                cap = cap ? cap * 2 : 16;
                PIDLIST_ABSOLUTE *more = realloc(ids, cap * sizeof *ids);
                if (!more) { free(w); ok = false; break; }
                ids = more;
            }
            ok = find_item(d, w, &ids[count]);
            if (ok) count++;
            if (ok && count == 1) {
                // The next time that this program asks, the picker starts here. Downloads and screenshots
                // do not count, because they come from a temporary folder that the user did not open.
                PathRemoveFileSpecW(w);
                if (!StrStrIW(w, L"\\VeinExplorer\\uploads")) RegSetKeyValueW(HKEY_CURRENT_USER, FOLDERS, program_name(), REG_SZ, w, (DWORD)((wcslen(w) + 1) * sizeof(wchar_t)));
            }
        }
        free(w);
    }
    ok = ok && count && SUCCEEDED(SHCreateShellItemArrayFromIDLists(count, (PCIDLIST_ABSOLUTE_ARRAY)ids, &d->items));
    for (UINT i = 0; i < count; i++) ILFree(ids[i]);
    free(ids);
    d->ours = ok;
    return ok;
}

// Lets the program refuse the selection, as it can with the real dialog.
static bool accepted(Dialog *d) {
    for (int i = 0; i < MAX_SINKS; i++)
        if (d->sinks[i] && IFileDialogEvents_OnFileOk(d->sinks[i], (IFileDialog *)d) == S_FALSE) return false;
    return true;
}

static HRESULT STDMETHODCALLTYPE d_show(IFileOpenDialog *self, HWND owner) {
    SELF;
    drop_items(d);
    d->closed = S_OK;
    FILEOPENDIALOGOPTIONS opts = 0;
    IFileOpenDialog_GetOptions(d->real, &opts);
    if (d->custom || (opts & FOS_ALLNONSTORAGEITEMS)) return IFileOpenDialog_Show(d->real, owner);
    if (owner) owner = GetAncestor(owner, GA_ROOT);
    HRESULT hr = S_OK;
    d_addref(self);
    for (;;) {
        Text ask = {0}, answer = {0};
        DWORD code = PICK_CANCELLED;
        bool ran = request(d, owner, opts, &ask) && run_picker(d, owner, &ask, &answer, &code);
        bool got = ran && code == PICK_DONE && take_answer(d, &answer);
        free(ask.p);
        free(answer.p);
        if (FAILED(d->closed)) { hr = d->closed; break; }
        if (ran && code == PICK_CANCELLED) { hr = HRESULT_FROM_WIN32(ERROR_CANCELLED); break; }
        // The user asked for the real dialog, or the picker failed.
        if (!got) { hr = IFileOpenDialog_Show(d->real, owner); break; }
        if (accepted(d)) break;
        if (d->save) {
            // Ask again and show the previous selection, so that the user changes only the incorrect part.
            PWSTR name = NULL;
            IShellItem *dir = NULL;
            if (SUCCEEDED(IFileOpenDialog_GetFileName(self, &name))) IFileOpenDialog_SetFileName(d->real, name);
            if (SUCCEEDED(IFileOpenDialog_GetFolder(self, &dir))) {
                IFileOpenDialog_SetFolder(self, dir);
                IShellItem_Release(dir);
            }
            CoTaskMemFree(name);
        }
        drop_items(d);
    }
    d_release(self);
    return hr;
}

// ---------------------------------------------------------------- settings that this object keeps and gives to the real dialog

static HRESULT STDMETHODCALLTYPE d_types(IFileOpenDialog *self, UINT n, const COMDLG_FILTERSPEC *f) {
    SELF;
    HRESULT hr = IFileOpenDialog_SetFileTypes(d->real, n, f);
    if (FAILED(hr)) return hr;
    drop_filters(d);
    d->filters = calloc((size_t)n * 2 + 1, sizeof(wchar_t *));
    if (!d->filters) return hr;
    for (UINT i = 0; i < n; i++) {
        d->filters[i * 2] = _wcsdup(f[i].pszName ? f[i].pszName : L"");
        d->filters[i * 2 + 1] = _wcsdup(f[i].pszSpec ? f[i].pszSpec : L"");
    }
    d->filter_count = n;
    return hr;
}
static HRESULT STDMETHODCALLTYPE d_set_type(IFileOpenDialog *self, UINT i) { SELF; d->filter = i; return IFileOpenDialog_SetFileTypeIndex(d->real, i); }
static HRESULT STDMETHODCALLTYPE d_get_type(IFileOpenDialog *self, UINT *i) {
    SELF;
    if (d->ours && i && d->filter) { *i = d->filter; return S_OK; }
    return IFileOpenDialog_GetFileTypeIndex(d->real, i);
}

static HRESULT STDMETHODCALLTYPE d_advise(IFileOpenDialog *self, IFileDialogEvents *e, DWORD *cookie) {
    SELF;
    HRESULT hr = IFileOpenDialog_Advise(d->real, e, cookie);
    for (int i = 0; SUCCEEDED(hr) && i < MAX_SINKS; i++) {
        if (d->sinks[i]) continue;
        d->sinks[i] = e;
        d->cookies[i] = *cookie;
        IFileDialogEvents_AddRef(e);
        break;
    }
    return hr;
}
static HRESULT STDMETHODCALLTYPE d_unadvise(IFileOpenDialog *self, DWORD cookie) {
    SELF;
    for (int i = 0; i < MAX_SINKS; i++) {
        if (!d->sinks[i] || d->cookies[i] != cookie) continue;
        IFileDialogEvents *e = d->sinks[i];
        d->sinks[i] = NULL;
        IFileDialogEvents_Release(e);
        break;
    }
    return IFileOpenDialog_Unadvise(d->real, cookie);
}

static HRESULT STDMETHODCALLTYPE d_set_opts(IFileOpenDialog *self, FILEOPENDIALOGOPTIONS o) { SELF; return IFileOpenDialog_SetOptions(d->real, o); }
static HRESULT STDMETHODCALLTYPE d_get_opts(IFileOpenDialog *self, FILEOPENDIALOGOPTIONS *o) { SELF; return IFileOpenDialog_GetOptions(d->real, o); }

static HRESULT STDMETHODCALLTYPE d_set_default_folder(IFileOpenDialog *self, IShellItem *it) {
    SELF;
    free(d->fallback);
    d->fallback = item_path(it);
    return IFileOpenDialog_SetDefaultFolder(d->real, it);
}
static HRESULT STDMETHODCALLTYPE d_set_folder(IFileOpenDialog *self, IShellItem *it) {
    SELF;
    free(d->folder);
    d->folder = item_path(it);
    return IFileOpenDialog_SetFolder(d->real, it);
}
static HRESULT first_item(Dialog *d, IShellItem **out) { return IShellItemArray_GetItemAt(d->items, 0, out); }
static HRESULT STDMETHODCALLTYPE d_get_folder(IFileOpenDialog *self, IShellItem **out) {
    SELF;
    if (!d->ours) return IFileOpenDialog_GetFolder(d->real, out);
    IShellItem *it = NULL;
    HRESULT hr = first_item(d, &it);
    if (FAILED(hr)) return hr;
    hr = IShellItem_GetParent(it, out);
    IShellItem_Release(it);
    return hr;
}
static HRESULT STDMETHODCALLTYPE d_selection(IFileOpenDialog *self, IShellItem **out) { SELF; return d->ours ? first_item(d, out) : IFileOpenDialog_GetCurrentSelection(d->real, out); }
static HRESULT STDMETHODCALLTYPE d_set_name(IFileOpenDialog *self, LPCWSTR w) { SELF; return IFileOpenDialog_SetFileName(d->real, w); }
static HRESULT STDMETHODCALLTYPE d_get_name(IFileOpenDialog *self, LPWSTR *out) {
    SELF;
    if (!d->ours) return IFileOpenDialog_GetFileName(d->real, out);
    IShellItem *it = NULL;
    HRESULT hr = first_item(d, &it);
    if (FAILED(hr)) return hr;
    hr = IShellItem_GetDisplayName(it, SIGDN_PARENTRELATIVEPARSING, out);
    IShellItem_Release(it);
    return hr;
}
static HRESULT STDMETHODCALLTYPE d_set_title(IFileOpenDialog *self, LPCWSTR w) { SELF; swap_str(&d->title, w); return IFileOpenDialog_SetTitle(d->real, w); }
static HRESULT STDMETHODCALLTYPE d_set_ok(IFileOpenDialog *self, LPCWSTR w) { SELF; swap_str(&d->ok, w); return IFileOpenDialog_SetOkButtonLabel(d->real, w); }
static HRESULT STDMETHODCALLTYPE d_set_name_label(IFileOpenDialog *self, LPCWSTR w) { SELF; return IFileOpenDialog_SetFileNameLabel(d->real, w); }
static HRESULT STDMETHODCALLTYPE d_result(IFileOpenDialog *self, IShellItem **out) { SELF; return d->ours ? first_item(d, out) : IFileOpenDialog_GetResult(d->real, out); }
static HRESULT STDMETHODCALLTYPE d_add_place(IFileOpenDialog *self, IShellItem *it, FDAP where) { SELF; return IFileOpenDialog_AddPlace(d->real, it, where); }
static HRESULT STDMETHODCALLTYPE d_set_ext(IFileOpenDialog *self, LPCWSTR w) { SELF; swap_str(&d->ext, w); return IFileOpenDialog_SetDefaultExtension(d->real, w); }
static HRESULT STDMETHODCALLTYPE d_close(IFileOpenDialog *self, HRESULT hr) {
    SELF;
    if (!d->child) return IFileOpenDialog_Close(d->real, hr);
    d->closed = FAILED(hr) ? hr : HRESULT_FROM_WIN32(ERROR_CANCELLED);
    TerminateProcess(d->child, PICK_CANCELLED);
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE d_set_guid(IFileOpenDialog *self, REFGUID g) { SELF; return IFileOpenDialog_SetClientGuid(d->real, g); }
static HRESULT STDMETHODCALLTYPE d_clear(IFileOpenDialog *self) { SELF; return IFileOpenDialog_ClearClientData(d->real); }
static HRESULT STDMETHODCALLTYPE d_set_filter(IFileOpenDialog *self, IShellItemFilter *f) { SELF; return IFileOpenDialog_SetFilter(d->real, f); }

static HRESULT all_items(Dialog *d, IShellItemArray **out) {
    *out = d->items;
    IShellItemArray_AddRef(d->items);
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE d_results(IFileOpenDialog *self, IShellItemArray **out) { SELF; return d->ours ? all_items(d, out) : IFileOpenDialog_GetResults(d->real, out); }
static HRESULT STDMETHODCALLTYPE d_selected(IFileOpenDialog *self, IShellItemArray **out) { SELF; return d->ours ? all_items(d, out) : IFileOpenDialog_GetSelectedItems(d->real, out); }

static IFileOpenDialogVtbl g_vtbl = {
    .QueryInterface = d_qi, .AddRef = d_addref, .Release = d_release, .Show = d_show,
    .SetFileTypes = d_types, .SetFileTypeIndex = d_set_type, .GetFileTypeIndex = d_get_type,
    .Advise = d_advise, .Unadvise = d_unadvise, .SetOptions = d_set_opts, .GetOptions = d_get_opts,
    .SetDefaultFolder = d_set_default_folder, .SetFolder = d_set_folder, .GetFolder = d_get_folder,
    .GetCurrentSelection = d_selection, .SetFileName = d_set_name, .GetFileName = d_get_name,
    .SetTitle = d_set_title, .SetOkButtonLabel = d_set_ok, .SetFileNameLabel = d_set_name_label,
    .GetResult = d_result, .AddPlace = d_add_place, .SetDefaultExtension = d_set_ext, .Close = d_close,
    .SetClientGuid = d_set_guid, .ClearClientData = d_clear, .SetFilter = d_set_filter,
    .GetResults = d_results, .GetSelectedItems = d_selected,
};

// ---------------------------------------------------------------- the functions that only a Save dialog has

#define REAL_SAVE ((IFileSaveDialog *)((Dialog *)self)->real)

static HRESULT STDMETHODCALLTYPE s_save_as(IFileSaveDialog *self, IShellItem *it) {
    SELF;
    HRESULT hr = IFileSaveDialog_SetSaveAsItem(REAL_SAVE, it);
    wchar_t *w = SUCCEEDED(hr) ? item_path(it) : NULL;
    if (w) {
        IFileOpenDialog_SetFileName(d->real, PathFindFileNameW(w));
        PathRemoveFileSpecW(w);
        swap_str(&d->folder, w);
    }
    free(w);
    return hr;
}
static HRESULT STDMETHODCALLTYPE s_set_props(IFileSaveDialog *self, IPropertyStore *p) { return IFileSaveDialog_SetProperties(REAL_SAVE, p); }
static HRESULT STDMETHODCALLTYPE s_collect(IFileSaveDialog *self, IPropertyDescriptionList *l, BOOL all) { return IFileSaveDialog_SetCollectedProperties(REAL_SAVE, l, all); }
static HRESULT STDMETHODCALLTYPE s_props(IFileSaveDialog *self, IPropertyStore **p) { return IFileSaveDialog_GetProperties(REAL_SAVE, p); }
static HRESULT STDMETHODCALLTYPE s_apply(IFileSaveDialog *self, IShellItem *it, IPropertyStore *p, HWND w, IFileOperationProgressSink *k) { return IFileSaveDialog_ApplyProperties(REAL_SAVE, it, p, w, k); }

// The first part is the table of the Open dialog, with the same slots.
#define SHARED offsetof(IFileSaveDialogVtbl, SetSaveAsItem)
_Static_assert(SHARED == offsetof(IFileOpenDialogVtbl, GetResults), "the two dialogs differ");
static IFileSaveDialogVtbl g_save_vtbl = {
    .SetSaveAsItem = s_save_as, .SetProperties = s_set_props, .SetCollectedProperties = s_collect,
    .GetProperties = s_props, .ApplyProperties = s_apply,
};

// ---------------------------------------------------------------- how to make a dialog

typedef HRESULT(STDAPICALLTYPE *GetClassFn)(REFCLSID, REFIID, void **);

// The Windows factory, directly from its DLL. A request to COM would come back to this code.
static HRESULT real_factory(REFCLSID cls, IClassFactory **out) {
    static HMODULE lib;
    if (!lib) lib = LoadLibraryExW(L"comdlg32.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    GetClassFn get = lib ? (GetClassFn)(void *)GetProcAddress(lib, "DllGetClassObject") : NULL;
    return get ? get(cls, &IID_IClassFactory, (void **)out) : E_FAIL;
}

static HRESULT STDMETHODCALLTYPE f_qi(IClassFactory *f, REFIID id, void **out) {
    if (IsEqualIID(id, &IID_IUnknown) || IsEqualIID(id, &IID_IClassFactory)) { *out = f; return S_OK; }
    *out = NULL;
    return E_NOINTERFACE;
}
static ULONG STDMETHODCALLTYPE f_ref(IClassFactory *f) { (void)f; return 2; }
static HRESULT STDMETHODCALLTYPE f_lock(IClassFactory *f, BOOL on) {
    (void)f;
    if (on) InterlockedIncrement(&g_objects); else InterlockedDecrement(&g_objects);
    return S_OK;
}
extern IClassFactory g_save_factory;
static HRESULT STDMETHODCALLTYPE f_make(IClassFactory *f, IUnknown *outer, REFIID id, void **out) {
    bool save = f == &g_save_factory;
    if (!out) return E_POINTER;
    *out = NULL;
    IClassFactory *real = NULL;
    HRESULT hr = real_factory(save ? &CLSID_FileSaveDialog : &CLSID_FileOpenDialog, &real);
    if (FAILED(hr)) return hr;
    if (outer) {
        hr = IClassFactory_CreateInstance(real, outer, id, out);
        IClassFactory_Release(real);
        return hr;
    }
    Dialog *d = calloc(1, sizeof *d);
    hr = d ? IClassFactory_CreateInstance(real, NULL, save ? &IID_IFileSaveDialog : &IID_IFileOpenDialog, (void **)&d->real) : E_OUTOFMEMORY;
    IClassFactory_Release(real);
    if (FAILED(hr)) { free(d); return hr; }
    d->v = save ? (IFileOpenDialogVtbl *)&g_save_vtbl : &g_vtbl;
    d->save = save;
    d->refs = 1;
    InterlockedIncrement(&g_objects);
    hr = d_qi((IFileOpenDialog *)d, id, out);
    d_release((IFileOpenDialog *)d);
    return hr;
}

static IClassFactoryVtbl g_factory_vtbl = {f_qi, f_ref, f_ref, f_make, f_lock};
static IClassFactory g_factory = {&g_factory_vtbl};
IClassFactory g_save_factory = {&g_factory_vtbl};

STDAPI DllGetClassObject(REFCLSID cls, REFIID id, void **out) {
    if (!out) return E_POINTER;
    *out = NULL;
    if (IsEqualCLSID(cls, &CLSID_FileOpenDialog)) return f_qi(&g_factory, id, out);
    return IsEqualCLSID(cls, &CLSID_FileSaveDialog) ? f_qi(&g_save_factory, id, out) : CLASS_E_CLASSNOTAVAILABLE;
}

STDAPI DllCanUnloadNow(void) { return g_objects ? S_FALSE : S_OK; }

BOOL WINAPI DllMain(HINSTANCE self, DWORD why, LPVOID reserved) {
    (void)reserved;
    if (why == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(self);
        memcpy(&g_save_vtbl, &g_vtbl, SHARED);
    }
    return TRUE;
}
