// Reads folders, and the data of the item at a path.
#include "posix.h"
#include <dirent.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#ifdef __APPLE__
#define MODIFIED(st) ((st).st_mtimespec)
// A program of macOS is a folder that users know as one file. It opens as a program, not as a folder.
static bool is_program(const char *name) {
    size_t n = strlen(name);
    return n > 4 && !strcasecmp(name + n - 4, ".app");
}
#else
#define MODIFIED(st) ((st).st_mtim)
static bool is_program(const char *name) { (void)name; return false; }
#endif

// One record: u8 flags (1 dir, 2 hidden, 4 link), u64 size, i64 unix ns, u32 name length, name. There is no record for a file that does not exist.
static void put_record(Blob *b, const char *full, const char *name) {
    struct stat own, led;
    if (lstat(full, &own) != 0) return;
    const char *slash = strrchr(name, '/');
    bool link = S_ISLNK(own.st_mode);
    bool isdir = link ? (stat(full, &led) == 0 && S_ISDIR(led.st_mode)) : S_ISDIR(own.st_mode);
    if (is_program(name)) isdir = false;
    uint8_t flags = (isdir ? 1 : 0) | ((slash ? slash[1] : name[0]) == '.' ? 2 : 0) | (link ? 4 : 0);
    uint64_t size = isdir ? 0 : (uint64_t)own.st_size;
    int64_t ns = (int64_t)MODIFIED(own).tv_sec * 1000000000LL + MODIFIED(own).tv_nsec;
    uint32_t name_len = (uint32_t)strlen(name);
    blob_put(b, &flags, 1); blob_put(b, &size, 8); blob_put(b, &ns, 8); blob_put(b, &name_len, 4);
    blob_put(b, name, name_len);
}

uint64_t vein_list(const uint8_t *path, size_t n, uint32_t *err) {
    *err = 0;
    char *dir = dup_range(path, n);
    Blob *b = blob_new();
    if (!dir || !b) { free(dir); blob_drop(b); *err = ENOMEM; return 0; }
    DIR *d = opendir(dir);
    if (!d) { *err = error_code(errno); free(dir); blob_drop(b); return 0; }
    struct dirent *de;
    while ((de = readdir(d))) {
        if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, "..")) continue;
        char *full = join2(dir, de->d_name);
        if (full) put_record(b, full, de->d_name);
        free(full);
    }
    closedir(d);
    free(dir);
    return (uint64_t)(uintptr_t)b;
}

// Reads a folder in steps. On these systems, the first step does all the work.
typedef struct Listing { uint64_t blob; uint32_t err; } Listing;

uint64_t vein_list_begin(const uint8_t *path, size_t n) {
    Listing *l = calloc(1, sizeof *l);
    if (l) l->blob = vein_list(path, n, &l->err);
    return (uint64_t)(uintptr_t)l;
}
// The records of files identified by their full paths. Files that do not exist have no record.
uint64_t vein_list_these(const uint8_t *list, size_t n) {
    Listing *l = calloc(1, sizeof *l);
    Blob *b = blob_new();
    char *all = dup_range(list, n);
    for (const char *p = all; l && b && all && p < all + n; p += strlen(p) + 1) put_record(b, p, p);
    free(all);
    if (l) l->blob = (uint64_t)(uintptr_t)b; else blob_drop(b);
    return (uint64_t)(uintptr_t)l;
}
uint32_t vein_list_wait(uint64_t h, uint32_t ms) { (void)h; (void)ms; return 1; }
uint64_t vein_list_end(uint64_t h, uint32_t *err) {
    Listing *l = (Listing *)(uintptr_t)h;
    if (!l) { *err = ENOMEM; return 0; }
    uint64_t blob = l->blob;
    *err = l->err;
    free(l);
    return blob;
}

// 0 missing, otherwise 1 | 2 dir (stat, follows links) | 4 link (lstat).
uint32_t vein_kind(const uint8_t *path, size_t n) {
    char *p = dup_range(path, n);
    if (!p) return 0;
    struct stat lst;
    uint32_t out = 0;
    if (lstat(p, &lst) == 0) {
        out = 1;
        if (S_ISLNK(lst.st_mode)) {
            out |= 4;
            struct stat st;
            if (stat(p, &st) == 0 && S_ISDIR(st.st_mode)) out |= 2;
        } else if (S_ISDIR(lst.st_mode)) out |= 2;
    }
    free(p);
    return out;
}
