// Reads a copy back from the drive and compares it with its original.
#include "posix.h"
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define CHUNK (1024 * 1024)
#define COPY_DIFFERS 9003u // ERR_DIFFERENT in errors.blood

// Opens the file so that the bytes come from the drive, and not from the memory of the system.
static int open_past_cache(const char *path) {
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return fd;
#ifdef __APPLE__
    fsync(fd);
    fcntl(fd, F_NOCACHE, 1);
#else
    fsync(fd);
    posix_fadvise(fd, 0, 0, POSIX_FADV_DONTNEED);
#endif
    return fd;
}

// Fills `into` up to the end of the file, for any size of each read. Returns -1 when a read fails.
static ssize_t read_chunk(int fd, uint8_t *into) {
    ssize_t got = 0;
    while (got < CHUNK) {
        ssize_t n = read(fd, into + got, (size_t)(CHUNK - got));
        if (n < 0 && errno == EINTR) continue;
        if (n < 0) return -1;
        if (n == 0) break;
        got += n;
    }
    return got;
}

static uint32_t compare(int a, int b, uint8_t *both) {
    for (;;) {
        if (vein_cancelled()) return ERR_CANCELLED;
        ssize_t x = read_chunk(a, both), y = x < 0 ? -1 : read_chunk(b, both + CHUNK);
        if (x < 0 || y < 0) return error_code(errno);
        if (x != y || memcmp(both, both + CHUNK, (size_t)x)) return COPY_DIFFERS;
        add_checked((uint64_t)x);
        if (x < CHUNK) return 0;
    }
}

// Returns 0 when `to` contains the same bytes as `from`. For any other result, removes `to`.
uint32_t verify_copy(const char *from, const char *to) {
    struct stat st;
    // A link has no bytes of its own.
    if (lstat(to, &st) == 0 && !S_ISREG(st.st_mode)) return 0;
    int a = open(from, O_RDONLY | O_CLOEXEC), b = open_past_cache(to);
    uint8_t *both = malloc(2 * CHUNK);
    uint32_t err = a < 0 || b < 0 ? error_code(errno) : !both ? ENOMEM : compare(a, b, both);
    if (a >= 0) close(a);
    if (b >= 0) close(b);
    free(both);
    if (err) unlink(to);
    return err;
}
