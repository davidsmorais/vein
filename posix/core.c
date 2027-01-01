// Text, blobs, the wake of the window and the progress of copies.
#include "posix.h"
#include <errno.h>
#include <limits.h>
#include <pwd.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

// The `ui` package of Blood supplies this function, linked into the same program.
extern uint64_t blood_ui_post_event(uint64_t host, uint64_t kind, uint64_t mods, int64_t a, int64_t b);

#define EV_HOTKEY 11u
#define WAKE_ID 77 // must agree with native.blood
#define WAKE_EVERY_MS 80u

static uint64_t g_host;
static atomic_int g_wake_pending;
// `g_done` counts in halves of a byte. When verification is on, a byte is half done after the copy.
static atomic_uint_fast64_t g_done, g_last_wake;
static atomic_uint g_rules;
static atomic_int g_cancel;

bool blob_put(Blob *b, const void *src, size_t n) {
    if (b->len + n > b->cap) {
        size_t cap = b->cap ? b->cap * 2 : 4096;
        while (cap < b->len + n) cap *= 2;
        uint8_t *p = realloc(b->data, cap);
        if (!p) return false;
        b->data = p; b->cap = cap;
    }
    if (n) memcpy(b->data + b->len, src, n);
    b->len += n;
    return true;
}
bool blob_puts(Blob *b, const char *s) { return blob_put(b, s, strlen(s) + 1); }
Blob *blob_new(void) { return calloc(1, sizeof(Blob)); }
void blob_drop(Blob *b) { if (b) { free(b->data); free(b); } }
char *dup_range(const uint8_t *s, size_t n) {
    char *p = malloc(n + 1);
    if (!p) return NULL;
    memcpy(p, s, n); p[n] = 0;
    return p;
}
const char *env_or(const char *k, const char *fb) { const char *v = getenv(k); return (v && *v) ? v : fb; }
char *home_dir(void) {
    const char *h = getenv("HOME");
    if (h && *h) return strdup(h);
    struct passwd *pw = getpwuid(getuid());
    return strdup(pw && pw->pw_dir ? pw->pw_dir : "/");
}
char *join2(const char *a, const char *b) {
    size_t la = strlen(a);
    bool slash = la && a[la - 1] == '/';
    char *p = malloc(la + strlen(b) + 2);
    if (!p) return NULL;
    sprintf(p, slash ? "%s%s" : "%s/%s", a, b);
    return p;
}
bool path_exists(const char *p) { struct stat st; return p && stat(p, &st) == 0; }

uint64_t vein_blob_len(uint64_t h) { return h ? ((Blob *)(uintptr_t)h)->len : 0; }
void vein_blob_take(uint64_t h, uint8_t *out, size_t cap) {
    Blob *b = (Blob *)(uintptr_t)h;
    if (!b) return;
    size_t n = b->len < cap ? b->len : cap;
    if (n) memcpy(out, b->data, n);
    blob_drop(b);
}

uint64_t now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000 + (uint64_t)ts.tv_nsec / 1000000;
}

// src/native/errors.blood uses the numbers of Linux. Only these numbers are different between the two systems.
uint32_t error_code(int error) {
    switch (error) {
        case EAGAIN: return 11;
        case ENAMETOOLONG: return 36;
        case ENOTEMPTY: return 39;
        case ELOOP: return 40;
        case ETIMEDOUT: return 110;
        default: return (uint32_t)error;
    }
}

void wake_start(uint64_t host) { g_host = host; }
void vein_wake(void) {
    if (g_host && atomic_exchange(&g_wake_pending, 1) == 0) blood_ui_post_event(g_host, EV_HOTKEY, 0, WAKE_ID, 0);
}
void vein_wake_ack(void) { atomic_store(&g_wake_pending, 0); }

void vein_progress_reset(void) { atomic_store(&g_done, 0); atomic_store(&g_cancel, 0); }
uint64_t vein_progress_done(void) { return atomic_load(&g_done) / 2; }
void vein_work_rules(uint32_t rules) { atomic_store(&g_rules, rules); }
bool work_rule(uint32_t rule) { return (atomic_load(&g_rules) & rule) != 0; }
void vein_cancel(void) { atomic_store(&g_cancel, 1); }
uint32_t vein_cancelled(void) { return atomic_load(&g_cancel) ? 1u : 0u; }
static void add_halves(uint64_t halves) {
    atomic_fetch_add(&g_done, halves);
    uint64_t now = now_ms();
    if (now - atomic_load(&g_last_wake) <= WAKE_EVERY_MS) return;
    atomic_store(&g_last_wake, now);
    vein_wake();
}
void add_done(uint64_t bytes) { add_halves(work_rule(RULE_VERIFY) ? bytes : 2 * bytes); }
void add_checked(uint64_t bytes) { add_halves(bytes); }

// The system copied no bytes, so there is nothing to verify. The file counts as complete. A folder counts as zero.
void vein_progress_moved(const uint8_t *path, size_t n) {
    char *p = dup_range(path, n);
    struct stat st;
    if (p && lstat(p, &st) == 0 && !S_ISDIR(st.st_mode)) add_halves(2 * (uint64_t)st.st_size);
    free(p);
}

// The working directory as a blob (path plus its NUL). The blob is empty on failure.
uint64_t vein_cwd(void) {
    char buf[PATH_MAX];
    Blob *b = blob_new();
    if (b && getcwd(buf, sizeof buf)) blob_puts(b, buf);
    return (uint64_t)(uintptr_t)b;
}
