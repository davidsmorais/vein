// One window for all: a socket receives the folders that later starts of the program ask for.
#include "posix.h"
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

static atomic_int g_quit;
static Blob g_inbox;
static pthread_mutex_t g_inbox_lock = PTHREAD_MUTEX_INITIALIZER;
static int g_listen_fd = -1;
static pthread_t g_inbox_thread;

static char *socket_path(void) {
    const char *rt = getenv("XDG_RUNTIME_DIR");
    if (rt && *rt) return join2(rt, "omavein.sock");
    char buf[256];
    snprintf(buf, sizeof buf, "/tmp/omavein-%d.sock", (int)getuid());
    return strdup(buf);
}
static char *absolute_path(const char *p) {
    if (p[0] == '/') {
        char *rp = realpath(p, NULL);
        return rp ? rp : strdup(p);
    }
    char cwd[PATH_MAX];
    if (!getcwd(cwd, sizeof cwd)) return strdup(p);
    char *j = join2(cwd, p);
    char *rp = j ? realpath(j, NULL) : NULL;
    if (rp) { free(j); return rp; }
    return j;
}
// A socket that programs started from here do not inherit.
static int new_socket(void) {
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd >= 0) fcntl(fd, F_SETFD, FD_CLOEXEC);
    return fd;
}
static int connect_socket(const char *sp) {
    int fd = new_socket();
    if (fd < 0) return -1;
    struct sockaddr_un sa = {.sun_family = AF_UNIX};
    if (strlen(sp) >= sizeof sa.sun_path) { close(fd); return -1; }
    strcpy(sa.sun_path, sp);
    if (connect(fd, (struct sockaddr *)&sa, sizeof sa) != 0) { close(fd); return -1; }
    return fd;
}
static void *inbox_main(void *arg) {
    (void)arg;
    while (!atomic_load(&g_quit)) {
        struct pollfd pfd = {.fd = g_listen_fd, .events = POLLIN};
        if (poll(&pfd, 1, 200) <= 0 || !(pfd.revents & POLLIN)) continue;
        int c = accept(g_listen_fd, NULL, NULL);
        if (c < 0) continue;
        fcntl(c, F_SETFD, FD_CLOEXEC);
        char buf[65536];
        ssize_t n;
        Blob *b = blob_new();
        while ((n = read(c, buf, sizeof buf)) > 0) blob_put(b, buf, (size_t)n);
        close(c);
        if (!b || !b->len) { blob_drop(b); continue; }
        blob_put(b, "", 1);
        pthread_mutex_lock(&g_inbox_lock);
        for (char *p = (char *)b->data; p && *p;) {
            char *nl = strchr(p, '\n');
            if (nl) *nl = 0;
            char *abs = absolute_path(p);
            if (abs) { blob_puts(&g_inbox, abs); free(abs); }
            if (!nl) break;
            p = nl + 1;
        }
        pthread_mutex_unlock(&g_inbox_lock);
        vein_wake();
        blob_drop(b);
    }
    return NULL;
}

uint32_t vein_running(void) {
    char *sp = socket_path();
    int fd = sp ? connect_socket(sp) : -1;
    free(sp);
    if (fd >= 0) close(fd);
    return fd >= 0 ? 1u : 0u;
}

// Gives a folder to the window that is already open. Returns 0 when no window can receive it.
uint32_t vein_hand_over(const uint8_t *path, size_t n) {
    char *p = dup_range(path, n);
    char *sp = socket_path();
    if (!p || !sp) { free(p); free(sp); return 0; }
    int fd = connect_socket(sp);
    free(sp);
    if (fd < 0) { free(p); return 0; }
    char *abs = absolute_path(p);
    free(p);
    const char *sendp = abs ? abs : "";
    size_t len = strlen(sendp);
    ssize_t w = write(fd, sendp, len);
    if (w == (ssize_t)len && write(fd, "\n", 1) == 1) { close(fd); free(abs); return 1; }
    close(fd); free(abs);
    return 0;
}

uint64_t vein_inbox_take(void) {
    pthread_mutex_lock(&g_inbox_lock);
    if (!g_inbox.len) { pthread_mutex_unlock(&g_inbox_lock); return 0; }
    Blob *b = blob_new();
    if (b) { *b = g_inbox; memset(&g_inbox, 0, sizeof g_inbox); }
    pthread_mutex_unlock(&g_inbox_lock);
    return (uint64_t)(uintptr_t)b;
}

// Takes control of the socket, unless another window has it. In that case, this window is a second window.
void inbox_start(void) {
    atomic_store(&g_quit, 0);
    char *path = socket_path();
    if (!path) return;
    int other = connect_socket(path);
    if (other >= 0) { close(other); free(path); return; }
    unlink(path); // a program that crashed left this file
    struct sockaddr_un sa = {.sun_family = AF_UNIX};
    int fd = new_socket();
    if (fd >= 0 && strlen(path) < sizeof sa.sun_path) {
        strcpy(sa.sun_path, path);
        if (bind(fd, (struct sockaddr *)&sa, sizeof sa) == 0 && listen(fd, 4) == 0) {
            g_listen_fd = fd;
            fd = -1;
            pthread_create(&g_inbox_thread, NULL, inbox_main, NULL);
        }
    }
    if (fd >= 0) close(fd);
    free(path);
}

void inbox_stop(void) {
    if (g_listen_fd < 0) return;
    atomic_store(&g_quit, 1);
    pthread_join(g_inbox_thread, NULL);
    close(g_listen_fd);
    g_listen_fd = -1;
    char *path = socket_path();
    if (path) unlink(path);
    free(path);
}
