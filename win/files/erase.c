// Deletes several files at a time, permanently.
#include "tree.h"
#include <stdlib.h>
#include <string.h>

volatile LONG *cancel_flag(void); // copy.c

static uint32_t erase_path(const wchar_t *path, DWORD attrs) {
    bool dir = attrs & FILE_ATTRIBUTE_DIRECTORY;
    if (dir ? RemoveDirectoryW(path) : DeleteFileW(path)) return 0;
    DWORD err = GetLastError();
    if (err == ERROR_ACCESS_DENIED && SetFileAttributesW(path, FILE_ATTRIBUTE_NORMAL) && (dir ? RemoveDirectoryW(path) : DeleteFileW(path))) return 0;
    // Another program deleted it first.
    return err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND ? 0 : blood_err(err);
}

static uint32_t erase_file(Tree *t, TreeDir *d, const wchar_t *name, uint64_t size, DWORD attrs) {
    (void)t; (void)size;
    wchar_t *path = path_join(d->src, name);
    uint32_t err = path ? erase_path(path, attrs) : blood_err(ERROR_NOT_ENOUGH_MEMORY);
    free(path);
    return err;
}

static uint32_t erase_folder(Tree *t, TreeDir *d) {
    (void)t;
    // The code already reported the items that stay in the folder.
    return d->failed ? 0 : erase_path(d->src, FILE_ATTRIBUTE_DIRECTORY);
}

// Deletes one file, or one folder and all its contents. Removes links and never follows them.
void erase_tree(const wchar_t *path, Blob *failures) {
    TreeJob job = {.file = erase_file, .leave = erase_folder, .stop = cancel_flag()};
    Tree t = {.job = &job};
    DWORD a = GetFileAttributesW(path);
    uint32_t err = a == INVALID_FILE_ATTRIBUTES ? blood_err(GetLastError()) : 0;
    if (!err && (a & FILE_ATTRIBUTE_DIRECTORY) && !(a & FILE_ATTRIBUTE_REPARSE_POINT)) tree_walk(&t, path, NULL, tree_threads(path));
    else if (!err) err = erase_path(path, a);
    if (err) {
        blob_put(failures, &err, sizeof err);
        blob_put_wide(failures, path);
    }
    if (t.failures.len) blob_put(failures, t.failures.data, t.failures.len);
    free(t.failures.data);
}

// Permanently deletes a list of paths with a NUL between them. Returns the same type of blob as `vein_copy_tree`.
uint64_t vein_erase(const uint8_t *list, size_t n) {
    Blob *out = blob_new();
    for (size_t i = 0; out && i < n && !*cancel_flag();) {
        size_t len = strnlen((const char *)list + i, n - i);
        wchar_t *w = widen_path(list + i, len);
        if (w) erase_tree(w, out);
        free(w);
        i += len + 1;
    }
    return (uint64_t)(uintptr_t)out;
}
