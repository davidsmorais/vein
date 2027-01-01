// Moves, creates, removes and examines files.
#include "posix.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#ifdef __APPLE__
// Moves a file and never overwrites another item. On macOS, a change of only the case of the same name is not a conflict.
static int rename_to_free_name(const char *from, const char *to) {
    struct stat a, b;
    bool same = !strcasecmp(from, to) && lstat(from, &a) == 0 && lstat(to, &b) == 0 && a.st_ino == b.st_ino && a.st_dev == b.st_dev;
    if (same) return rename(from, to);
    if (renamex_np(from, to, RENAME_EXCL) == 0) return 0;
    if (errno != ENOTSUP) return -1;
    // Some network drives cannot guarantee this, so look first.
    if (path_exists(to)) { errno = EEXIST; return -1; }
    return rename(from, to);
}
#else
// Moves a file and does not overwrite another item.
static int rename_to_free_name(const char *from, const char *to) {
    struct stat st;
    if (lstat(to, &st) == 0) { errno = EEXIST; return -1; }
    return rename(from, to);
}
#endif

// EXDEV does not change. The caller then copies the files.
uint32_t vein_move(const uint8_t *from, size_t fn, const uint8_t *to, size_t tn) {
    char *f = dup_range(from, fn), *t = dup_range(to, tn);
    uint32_t err = (f && t) ? 0 : ENOMEM;
    if (!err && rename_to_free_name(f, t) != 0) err = error_code(errno);
    free(f); free(t);
    return err;
}

uint32_t vein_mkdir(const uint8_t *path, size_t n) {
    char *p = dup_range(path, n);
    uint32_t err = p ? (mkdir(p, 0755) == 0 ? 0 : error_code(errno)) : ENOMEM;
    free(p);
    return err;
}

// Removes one file, link or empty directory.
uint32_t vein_remove(const uint8_t *path, size_t n) {
    char *p = dup_range(path, n);
    uint32_t err = ENOMEM;
    if (p) {
        struct stat lst;
        if (lstat(p, &lst) != 0) err = error_code(errno);
        else {
            int rc = S_ISDIR(lst.st_mode) ? rmdir(p) : unlink(p);
            err = rc == 0 ? 0 : error_code(errno);
        }
    }
    free(p);
    return err;
}

uint32_t remove_tree(const char *p) {
    struct stat lst;
    if (lstat(p, &lst) != 0) return error_code(errno);
    if (S_ISDIR(lst.st_mode)) {
        DIR *d = opendir(p);
        if (d) {
            struct dirent *de;
            uint32_t err = 0;
            while ((de = readdir(d))) {
                if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, "..")) continue;
                char *c = join2(p, de->d_name);
                uint32_t e = c ? remove_tree(c) : ENOMEM;
                if (e && !err) err = e;
                free(c);
            }
            closedir(d);
            if (err) return err;
        }
        return rmdir(p) == 0 ? 0 : error_code(errno);
    }
    if (unlink(p) == 0) return 0;
    if (errno == EACCES) { chmod(p, 0600); if (unlink(p) == 0) return 0; }
    return error_code(errno);
}

uint32_t vein_new_file(const uint8_t *path, size_t n) {
    char *p = dup_range(path, n);
    if (!p) return ENOMEM;
    int fd = open(p, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644);
    uint32_t err = fd < 0 ? error_code(errno) : 0;
    if (fd >= 0) close(fd);
    free(p);
    return err;
}

uint64_t vein_read_head(const uint8_t *path, size_t n, uint32_t most) {
    Blob *b = blob_new();
    char *p = dup_range(path, n);
    int fd = p ? open(p, O_RDONLY | O_CLOEXEC | O_NONBLOCK) : -1;
    struct stat st;
    uint8_t *buf = fd >= 0 && !fstat(fd, &st) && S_ISREG(st.st_mode) ? malloc(most) : NULL;
    ssize_t got = buf ? read(fd, buf, most) : 0;
    if (b && got > 0) blob_put(b, buf, (size_t)got);
    free(buf);
    if (fd >= 0) close(fd);
    free(p);
    return (uint64_t)(uintptr_t)b;
}
