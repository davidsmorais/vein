// Copying and deleting for good. Nothing here ever writes over a file, and links are never followed.
#include "../../posix/posix.h"
#include <copyfile.h>
#include <dirent.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

// Problems go in records: a u32 code and the path, NUL terminated.
void fail_put(Blob *failures, const char *path, uint32_t code) {
    blob_put(failures, &code, 4);
    blob_puts(failures, path);
}

typedef struct CopyWatch {
    uint64_t seen;    // Bytes of this file told as done
    int write_error;  // errno of a write that failed, since stopping the copy replaces it
} CopyWatch;

static int on_progress(int what, int stage, copyfile_state_t state, const char *from, const char *to, void *ctx) {
    (void)from; (void)to;
    CopyWatch *watch = ctx;
    // Carrying on after a failed write means trying it again, for ever when the drive is full.
    if (what == COPYFILE_COPY_DATA && stage == COPYFILE_ERR) {
        watch->write_error = errno;
        return COPYFILE_QUIT;
    }
    off_t now = 0;
    if (what == COPYFILE_COPY_DATA && stage == COPYFILE_PROGRESS && copyfile_state_get(state, COPYFILE_STATE_COPIED, &now) == 0) {
        add_done((uint64_t)now - watch->seen);
        watch->seen = (uint64_t)now;
    }
    return vein_cancelled() ? COPYFILE_QUIT : COPYFILE_CONTINUE;
}

// On the same drive the copy shares its data with the original and is ready at once. A cancelled
// or failed copy leaves no partial file behind.
static uint32_t copy_one(const char *from, const char *to) {
    struct stat st;
    if (lstat(from, &st) != 0) return error_code(errno);
    copyfile_state_t state = copyfile_state_alloc();
    CopyWatch watch = {0};
    copyfile_state_set(state, COPYFILE_STATE_STATUS_CB, on_progress);
    copyfile_state_set(state, COPYFILE_STATE_STATUS_CTX, &watch);
    int error = copyfile(from, to, state, COPYFILE_CLONE) == 0 ? 0 : errno;
    copyfile_state_free(state);
    if (error && watch.write_error) error = watch.write_error;
    if (!error) {
        if ((uint64_t)st.st_size > watch.seen) add_done((uint64_t)st.st_size - watch.seen);
        return work_rule(RULE_VERIFY) ? verify_copy(from, to) : 0;
    }
    if (error != EEXIST) unlink(to);
    return vein_cancelled() ? ERR_CANCELLED : error_code(error);
}

uint32_t vein_copy_file(const uint8_t *from, size_t fn, const uint8_t *to, size_t tn) {
    char *f = dup_range(from, fn), *t = dup_range(to, tn);
    uint32_t err = f && t ? copy_one(f, t) : ENOMEM;
    free(f); free(t);
    return err;
}

static bool is_folder(const char *path) { struct stat st; return lstat(path, &st) == 0 && S_ISDIR(st.st_mode); }

// Calls `each` with every child of a folder. Answers errno.
static int for_children(const char *dir, void (*each)(const char *child, const char *name, void *ctx), void *ctx) {
    DIR *d = opendir(dir);
    if (!d) return errno;
    for (struct dirent *e; (e = readdir(d)) && !vein_cancelled();) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        char *child = join2(dir, e->d_name);
        if (child) each(child, e->d_name, ctx);
        free(child);
    }
    closedir(d);
    return 0;
}

typedef struct CopyInto { const char *to; Blob *failures; } CopyInto;
static void copy_folder(const char *from, const char *to, Blob *failures);

static void copy_child(const char *child, const char *name, void *ctx) {
    CopyInto *into = ctx;
    char *to = join2(into->to, name);
    if (to && is_folder(child)) copy_folder(child, to, into->failures);
    else {
        uint32_t err = to ? copy_one(child, to) : ENOMEM;
        if (err && err != ERR_CANCELLED) fail_put(into->failures, child, err);
    }
    free(to);
}

static void copy_folder(const char *from, const char *to, Blob *failures) {
    // Its own permissions come last, since they may not let anything be written into it.
    if (mkdir(to, 0700) != 0) { fail_put(failures, from, error_code(errno)); return; }
    CopyInto into = {.to = to, .failures = failures};
    int error = for_children(from, copy_child, &into);
    if (error) fail_put(failures, from, error_code(error));
    copyfile(from, to, NULL, COPYFILE_METADATA | COPYFILE_NOFOLLOW);
}

// Copies a folder and all below it to `to`, which must not exist. Answers with the problems.
uint64_t vein_copy_tree(const uint8_t *from, size_t fn, const uint8_t *to, size_t tn) {
    char *f = dup_range(from, fn), *t = dup_range(to, tn);
    Blob *failures = blob_new();
    if (f && t && failures) copy_folder(f, t, failures);
    free(f); free(t);
    return (uint64_t)(uintptr_t)failures;
}

// Copies files in pairs, source and destination in turn, each followed by a NUL. Answers with a
// u32 code for each pair.
uint64_t vein_copy_files(const uint8_t *pairs, size_t n) {
    char *all = dup_range(pairs, n);
    Blob *codes = blob_new();
    for (char *from = all; codes && from && from < all + n;) {
        char *to = from + strlen(from) + 1;
        if (to >= all + n) break;
        uint32_t code = vein_cancelled() ? ERR_CANCELLED : copy_one(from, to);
        blob_put(codes, &code, 4);
        from = to + strlen(to) + 1;
    }
    free(all);
    return (uint64_t)(uintptr_t)codes;
}

static void erase_one(const char *path, const char *name, void *failures) {
    (void)name;
    size_t before = ((Blob *)failures)->len;
    bool folder = is_folder(path);
    if (folder) {
        int error = for_children(path, erase_one, failures);
        if (error) fail_put(failures, path, error_code(error));
    }
    // A folder that something is left in has been told about already.
    if (vein_cancelled() || ((Blob *)failures)->len != before) return;
    if ((folder ? rmdir(path) : unlink(path)) != 0) fail_put(failures, path, error_code(errno));
}

// Deletes a NUL separated list for good. Answers with the problems.
uint64_t vein_erase(const uint8_t *list, size_t n) {
    char *all = dup_range(list, n);
    Blob *failures = blob_new();
    for (char *p = all; failures && p && p < all + n && !vein_cancelled(); p += strlen(p) + 1) erase_one(p, "", failures);
    free(all);
    return (uint64_t)(uintptr_t)failures;
}
