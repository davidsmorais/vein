// POSIX/Linux glue for VeinExplorer, the counterpart of the files in win/.
// Same vein_* ABI, same blob/record formats, so native.blood is shared:
// - listing records: u8 flags (1 dir, 2 hidden, 4 link), u64 size, i64 unix ns, u32 name len, name
// - places/drives:   NUL separated pairs (drives: u64 total, u64 free, u64 kind, path NUL, label NUL)
// - clipboard blob:  u8 cut, then paths NUL separated (freedesktop text/uri-list via wl-copy)
// - trash:           freedesktop Trash spec (~/.local/share/Trash) for non-permanent deletes
// - watching:        inotify, one wd per slot
// - hand-off:        a Unix socket in $XDG_RUNTIME_DIR lets `vein /folder` reach the running window
// Drag and drop in/out of other programs and the Windows jump list have no equivalent here:
// the Blood ui Linux host exposes no data-device/DnD, so those entry points are inert no-ops
// (internal pane-to-pane drag, which is pure Blood, works as on Windows).
#define _GNU_SOURCE
#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <mntent.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdio.h>
#include <sys/inotify.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/sysmacros.h>
#include <sys/types.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <dirent.h>
#include <pwd.h>

// Provided by Blood's `ui` package, linked into the same program.
extern uint64_t blood_ui_post_event(uint64_t host, uint64_t kind, uint64_t mods, int64_t a, int64_t b);

#define EV_HOTKEY 11u
#define WAKE_ID 77
#define WATCH_SLOTS 3
#define ERR_CANCELLED 1223u
#define ERR_NOT_SAME_DEVICE 18u // EXDEV, kept numeric in native.blood

static uint64_t g_host;
static atomic_int g_wake_pending;
static atomic_int g_quit;

// ---------------------------------------------------------------- strings and blobs

typedef struct Blob { size_t len, cap; uint8_t *data; } Blob;

static bool blob_put(Blob *b, const void *src, size_t n) {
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
static bool blob_puts(Blob *b, const char *s) { return blob_put(b, s, strlen(s) + 1); } // keeps NUL separator
static Blob *blob_new(void) { return calloc(1, sizeof(Blob)); }
static void blob_drop(Blob *b) { if (b) { free(b->data); free(b); } }
// A NUL-terminated copy of a Blood [u8] argument.
static char *dup_range(const uint8_t *s, size_t n) {
    char *p = malloc(n + 1);
    if (!p) return NULL;
    memcpy(p, s, n); p[n] = 0;
    return p;
}
static const char *env_or(const char *k, const char *fb) { const char *v = getenv(k); return (v && *v) ? v : fb; }
static char *home_dir(void) {
    const char *h = getenv("HOME");
    if (h && *h) return strdup(h);
    struct passwd *pw = getpwuid(getuid());
    return strdup(pw && pw->pw_dir ? pw->pw_dir : "/");
}
static char *join2(const char *a, const char *b) {
    size_t la = strlen(a);
    bool slash = la && a[la - 1] == '/';
    char *p = malloc(la + strlen(b) + 2);
    if (!p) return NULL;
    sprintf(p, slash ? "%s%s" : "%s/%s", a, b);
    return p;
}
static bool path_exists(const char *p) { struct stat st; return p && stat(p, &st) == 0; }

uint64_t vein_blob_len(uint64_t h) { return h ? ((Blob *)(uintptr_t)h)->len : 0; }
void vein_blob_take(uint64_t h, uint8_t *out, size_t cap) {
    Blob *b = (Blob *)(uintptr_t)h;
    if (!b) return;
    size_t n = b->len < cap ? b->len : cap;
    if (n) memcpy(out, b->data, n);
    blob_drop(b);
}

// ---------------------------------------------------------------- waking the UI

void vein_wake(void) {
    if (g_host && atomic_exchange(&g_wake_pending, 1) == 0)
        blood_ui_post_event(g_host, EV_HOTKEY, 0, WAKE_ID, 0);
}
void vein_wake_ack(void) { atomic_store(&g_wake_pending, 0); }

// ---------------------------------------------------------------- progress / cancel

static atomic_uint_fast64_t g_done;
static atomic_int g_cancel;
void vein_progress_reset(void) { atomic_store(&g_done, 0); atomic_store(&g_cancel, 0); }
uint64_t vein_progress_done(void) { return atomic_load(&g_done); }
void vein_cancel(void) { atomic_store(&g_cancel, 1); }
uint32_t vein_cancelled(void) { return atomic_load(&g_cancel) ? 1u : 0u; }
static uint64_t now_ms(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000; }

// ---------------------------------------------------------------- listing

// One record: u8 flags (1 dir, 2 hidden, 4 link), u64 size, i64 unix ns, u32 name length, name. Nothing for a file that is gone.
static void put_record(Blob *b, const char *full, const char *name) {
    struct stat own, led;
    if (lstat(full, &own) != 0) return;
    const char *slash = strrchr(name, '/');
    bool link = S_ISLNK(own.st_mode);
    bool isdir = link ? (stat(full, &led) == 0 && S_ISDIR(led.st_mode)) : S_ISDIR(own.st_mode);
    uint8_t flags = (isdir ? 1 : 0) | ((slash ? slash[1] : name[0]) == '.' ? 2 : 0) | (link ? 4 : 0);
    uint64_t size = isdir ? 0 : (uint64_t)own.st_size;
    int64_t ns = (int64_t)own.st_mtime * 1000000000LL + own.st_mtim.tv_nsec;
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
    if (!d) { *err = (uint32_t)errno; free(dir); blob_drop(b); return 0; }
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

// Reading a folder in steps. Here it is all done in the first one.
typedef struct Listing { uint64_t blob; uint32_t err; } Listing;

uint64_t vein_list_begin(const uint8_t *path, size_t n) {
    Listing *l = calloc(1, sizeof *l);
    if (l) l->blob = vein_list(path, n, &l->err);
    return (uint64_t)(uintptr_t)l;
}
// The records of files named by their whole paths, without those that are gone.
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

// name NUL path NUL, for each XDG user folder that exists.
uint64_t vein_places(void) {
    Blob *b = blob_new();
    if (!b) return 0;
    char *home = home_dir();
    static const struct { const char *name, *xdg, *fb; } P[] = {
        {"Home", NULL, ""}, {"Desktop", "XDG_DESKTOP_DIR", "Desktop"}, {"Downloads", "XDG_DOWNLOADS_DIR", "Downloads"},
        {"Documents", "XDG_DOCUMENTS_DIR", "Documents"}, {"Pictures", "XDG_PICTURES_DIR", "Pictures"},
        {"Music", "XDG_MUSIC_DIR", "Music"}, {"Videos", "XDG_VIDEOS_DIR", "Videos"},
    };
    for (size_t i = 0; i < sizeof P / sizeof P[0]; i++) {
        const char *v = P[i].xdg ? getenv(P[i].xdg) : NULL;
        char *path = NULL;
        if (v && *v && v[0] == '/') path = strdup(v);
        else if (i == 0) path = strdup(home);
        else path = join2(home, P[i].fb);
        if (path_exists(path)) { blob_puts(b, P[i].name); blob_puts(b, path); }
        free(path);
    }
    free(home);
    return (uint64_t)(uintptr_t)b;
}

// What is said of each drive, in step with `read_drives` in src/workers/errand_lane.blood.
#define DRIVE_INTERNAL 0u
#define DRIVE_EXTERNAL 1u
#define DRIVE_NETWORK 2u
#define DRIVE_CONNECTED 4u // a bit beside the kind: it can be taken off this computer

static bool is_network_system(const char *type) {
    static const char *const TYPES[] = {"nfs", "nfs4", "cifs", "smb3", "fuse.sshfs", "fuse.rclone", "fuse.curlftpfs", "davfs", "fuse.davfs2"};
    for (size_t i = 0; i < sizeof TYPES / sizeof TYPES[0]; i++) if (!strcmp(type, TYPES[i])) return true;
    return false;
}

// Whether the disk with this device number is one that can be unplugged. A partition says so
// through the disk it is on, which is the folder above it.
static bool is_removable(dev_t dev) {
    static const char *const PLACES[] = {"removable", "../removable"};
    for (int i = 0; i < 2; i++) {
        char path[128], answer = '0';
        snprintf(path, sizeof path, "/sys/dev/block/%u:%u/%s", major(dev), minor(dev), PLACES[i]);
        int fd = open(path, O_RDONLY | O_CLOEXEC);
        if (fd < 0) continue;
        if (read(fd, &answer, 1) != 1) answer = '0';
        close(fd);
        return answer == '1';
    }
    return false;
}

static uint64_t drive_kind(const char *path) {
    uint64_t kind = DRIVE_INTERNAL;
    FILE *f = setmntent("/proc/self/mounts", "r");
    for (struct mntent *m; f && (m = getmntent(f));) if (!strcmp(m->mnt_dir, path) && is_network_system(m->mnt_type)) kind = DRIVE_NETWORK;
    if (f) endmntent(f);
    if (kind != DRIVE_INTERNAL) return kind;
    // The desktop mounts what is plugged in below these two, whether the disk calls itself removable or not.
    if (!strncmp(path, "/run/media/", 11) || !strncmp(path, "/media/", 7)) return DRIVE_EXTERNAL;
    struct stat st;
    return stat(path, &st) == 0 && is_removable(st.st_dev) ? DRIVE_EXTERNAL : DRIVE_INTERNAL;
}

static void put_drive(Blob *b, uint64_t total, uint64_t freeb, uint64_t kind, const char *path, const char *label) {
    blob_put(b, &total, 8);
    blob_put(b, &freeb, 8);
    blob_put(b, &kind, 8);
    blob_puts(b, path);
    blob_puts(b, label);
}

// Where the desktop shows the servers it is connected to, one folder each.
static char *servers_dir(void) {
    char path[64];
    snprintf(path, sizeof path, "/run/user/%u/gvfs", (unsigned)getuid());
    return strdup(path);
}

// A folder there is called like `sftp:host=example.org,user=me`. Its host is what people know.
static void put_servers(Blob *b) {
    char *dir = servers_dir();
    DIR *d = dir ? opendir(dir) : NULL;
    for (struct dirent *e; d && (e = readdir(d));) {
        if (e->d_name[0] == '.') continue;
        char *path = join2(dir, e->d_name), label[256];
        const char *host = strstr(e->d_name, "host=");
        if (!host) host = strstr(e->d_name, "server=");
        host = host ? strchr(host, '=') + 1 : e->d_name;
        snprintf(label, sizeof label, "%.*s", (int)strcspn(host, ","), host);
        if (path) put_drive(b, 0, 0, DRIVE_NETWORK | DRIVE_CONNECTED, path, label);
        free(path);
    }
    if (d) closedir(d);
    free(dir);
}

// Records: u64 total, u64 free, u64 kind, path NUL, label NUL. Mount points, deduplicated, that statvfs accepts.
uint64_t vein_drives(void) {
    Blob *b = blob_new();
    if (!b) return 0;
    char *home = home_dir();
    char *cands[64]; int nc = 0;
    char *add = NULL;
    #define ADD(p) do { if (nc < 64) cands[nc++] = (p); } while (0)
    ADD(strdup("/"));
    if (home && strcmp(home, "/") && strcmp(home, "/home")) ADD(strdup(home));
    ADD(strdup("/home"));
    ADD(strdup("/mnt"));
    char *runmedia = join2("/run/media", env_or("USER", ""));
    const char *roots[2] = {runmedia, "/media"};
    for (int r = 0; r < 2; r++) {
        DIR *d = opendir(roots[r]);
        if (!d) continue;
        const char *uid = env_or("USER", "");
        char *base = (r == 0 && *uid) ? join2(roots[r], uid) : strdup(roots[r]);
        DIR *bd = opendir(base);
        if (bd) {
            struct dirent *de;
            while ((de = readdir(bd)) && nc < 60) {
                if (de->d_name[0] == '.') continue;
                ADD(join2(base, de->d_name));
            }
            closedir(bd);
        }
        free(base);
        closedir(d);
    }
    for (int i = 0; i < nc; i++) {
        struct statvfs sv;
        if (statvfs(cands[i], &sv) != 0 || sv.f_blocks == 0) { free(cands[i]); continue; }
        bool dup = false;
        for (int j = 0; j < i; j++) if (cands[j] && !strcmp(cands[j], cands[i])) dup = true;
        if (dup) { free(cands[i]); continue; }
        uint64_t total = (uint64_t)sv.f_blocks * sv.f_bsize, freeb = (uint64_t)sv.f_bavail * sv.f_bsize;
        const char *base = strrchr(cands[i], '/');
        const char *label = (base && base[1]) ? base + 1 : cands[i];
        put_drive(b, total, freeb, drive_kind(cands[i]), cands[i], label);
        free(cands[i]);
    }
    put_servers(b);
    free(add); free(runmedia); free(home);
    return (uint64_t)(uintptr_t)b;
}

// ---------------------------------------------------------------- file operations

static uint32_t copy_one(const char *from, const char *to) {
    struct stat lst;
    if (lstat(from, &lst) != 0) return (uint32_t)errno;
    if (S_ISLNK(lst.st_mode)) {
        char target[PATH_MAX];
        ssize_t n = readlink(from, target, sizeof target - 1);
        if (n < 0) return (uint32_t)errno;
        target[n] = 0;
        return symlink(target, to) == 0 ? 0 : (uint32_t)errno;
    }
    int in = open(from, O_RDONLY | O_CLOEXEC);
    if (in < 0) return (uint32_t)errno;
    int out = open(to, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, lst.st_mode & 0777 ? lst.st_mode & 0777 : 0644);
    if (out < 0) { int e = errno; close(in); return (uint32_t)e; }
    uint8_t buf[256 * 1024];
    uint64_t last_wake = now_ms();
    ssize_t r;
    uint32_t err = 0;
    while ((r = read(in, buf, sizeof buf)) > 0) {
        ssize_t off = 0;
        while (off < r) {
            ssize_t w = write(out, buf + off, (size_t)(r - off));
            if (w < 0) { err = (uint32_t)errno; break; }
            off += w;
        }
        if (err) break;
        atomic_fetch_add(&g_done, (uint_fast64_t)r);
        uint64_t t = now_ms();
        if (t - last_wake > 80) { last_wake = t; vein_wake(); }
        if (atomic_load(&g_cancel)) { err = ERR_CANCELLED; break; }
    }
    if (!err && r < 0) err = (uint32_t)errno;
    close(in);
    if (close(out) != 0 && !err) err = (uint32_t)errno;
    if (err) unlink(to); // never leave a partial file behind
    return err;
}

// Never overwrites. A cancelled copy leaves no partial file behind.
uint32_t vein_copy_file(const uint8_t *from, size_t fn, const uint8_t *to, size_t tn) {
    char *f = dup_range(from, fn), *t = dup_range(to, tn);
    uint32_t err = (f && t) ? copy_one(f, t) : ENOMEM;
    free(f); free(t);
    return err;
}

// rename(2), refusing to overwrite (rename(2) alone would). EXDEV stays EXDEV for the copy fallback.
uint32_t vein_move(const uint8_t *from, size_t fn, const uint8_t *to, size_t tn) {
    char *f = dup_range(from, fn), *t = dup_range(to, tn);
    uint32_t err = (f && t) ? 0 : ENOMEM;
    if (!err) {
        struct stat st;
        if (lstat(t, &st) == 0) err = EEXIST;
        else if (rename(f, t) != 0) err = (uint32_t)errno;
    }
    free(f); free(t);
    return err;
}

uint32_t vein_mkdir(const uint8_t *path, size_t n) {
    char *p = dup_range(path, n);
    uint32_t err = p ? (mkdir(p, 0755) == 0 ? 0 : (uint32_t)errno) : ENOMEM;
    free(p);
    return err;
}

// Removes one file, link or empty directory.
uint32_t vein_remove(const uint8_t *path, size_t n) {
    char *p = dup_range(path, n);
    uint32_t err = ENOMEM;
    if (p) {
        struct stat lst;
        if (lstat(p, &lst) != 0) err = (uint32_t)errno;
        else {
            int rc = S_ISDIR(lst.st_mode) ? rmdir(p) : unlink(p);
            err = rc == 0 ? 0 : (uint32_t)errno;
        }
    }
    free(p);
    return err;
}

static uint32_t remove_tree(const char *p) {
    struct stat lst;
    if (lstat(p, &lst) != 0) return (uint32_t)errno;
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
        return rmdir(p) == 0 ? 0 : (uint32_t)errno;
    }
    if (unlink(p) == 0) return 0;
    if (errno == EACCES) { chmod(p, 0600); if (unlink(p) == 0) return 0; }
    return (uint32_t)errno;
}

static uint32_t copy_tree(const char *from, const char *to) {
    struct stat lst;
    if (lstat(from, &lst) != 0) return (uint32_t)errno;
    if (!S_ISDIR(lst.st_mode)) return copy_one(from, to);
    if (mkdir(to, lst.st_mode & 0777 ? lst.st_mode & 0777 : 0755) != 0) return (uint32_t)errno;
    DIR *d = opendir(from);
    if (!d) return (uint32_t)errno;
    struct dirent *de;
    uint32_t err = 0;
    while ((de = readdir(d))) {
        if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, "..")) continue;
        char *c = join2(from, de->d_name), *t = join2(to, de->d_name);
        uint32_t e = (c && t) ? copy_tree(c, t) : ENOMEM;
        if (e && !err) err = e;
        free(c); free(t);
        if (atomic_load(&g_cancel)) { err = ERR_CANCELLED; break; }
    }
    closedir(d);
    return err;
}

// Freedesktop trash: move into $XDG_DATA_HOME/Trash with a .trashinfo sidecar.
static char *trash_dir(const char *sub) {
    const char *xdg = getenv("XDG_DATA_HOME");
    char *base = NULL;
    if (xdg && *xdg) base = strdup(xdg);
    else { char *h = home_dir(); base = join2(h, ".local/share"); free(h); }
    char *td = join2(base, "Trash");
    free(base);
    if (!sub) return td;
    char *p = join2(td, sub);
    free(td);
    return p;
}
static void ensure_dir(const char *p) {
    if (!p) return;
    char *tmp = strdup(p);
    for (char *q = tmp + 1; *q; q++) if (*q == '/') { *q = 0; mkdir(tmp, 0755); *q = '/'; }
    mkdir(tmp, 0755);
    free(tmp);
}
static char *uri_encode_path(const char *p) {
    Blob *b = blob_new();
    for (const unsigned char *s = (const unsigned char *)p; *s; s++) {
        unsigned char c = *s;
        bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
                  c == '/' || c == '.' || c == '_' || c == '-' || c == '~';
        if (ok) blob_put(b, s, 1);
        else { char enc[4]; sprintf(enc, "%%%02X", c); blob_put(b, enc, 3); }
    }
    blob_put(b, "", 1);
    char *out = (char *)b->data; free(b);
    return out;
}
static uint32_t trash_one(const char *path) {
    char *abs = NULL;
    if (path[0] == '/') abs = strdup(path);
    else {
        char cwd[PATH_MAX];
        if (!getcwd(cwd, sizeof cwd)) return (uint32_t)errno;
        abs = join2(cwd, path);
    }
    if (!abs) return ENOMEM;
    char *files = trash_dir("files"), *info = trash_dir("info");
    if (!files || !info) { free(abs); free(files); free(info); return ENOMEM; }
    ensure_dir(files); ensure_dir(info);
    const char *base = strrchr(abs, '/');
    base = base ? base + 1 : abs;
    if (!*base) base = "trashed";
    uint32_t err = 0;
    char *dest = NULL, *infodest = NULL;
    for (int k = 1; k < 1000 && !dest; k++) {
        char name[NAME_MAX + 32];
        if (k == 1) snprintf(name, sizeof name, "%s", base);
        else snprintf(name, sizeof name, "%s.%d", base, k);
        char *cand = join2(files, name);
        struct stat st;
        if (cand && lstat(cand, &st) != 0) {
            dest = cand;
            char iname[NAME_MAX + 40];
            snprintf(iname, sizeof iname, "%s.trashinfo", name);
            infodest = join2(info, iname);
        } else free(cand);
    }
    if (!dest || !infodest) err = EEXIST;
    if (!err && rename(abs, dest) != 0) {
        if (errno == EXDEV) { err = copy_tree(abs, dest); if (!err) err = remove_tree(abs); }
        else err = (uint32_t)errno;
    }
    if (!err) {
        time_t t = time(NULL);
        char when[32]; strftime(when, sizeof when, "%Y-%m-%dT%H:%M:%S", localtime(&t));
        char *enc = uri_encode_path(abs);
        FILE *f = fopen(infodest, "w");
        if (f) { fprintf(f, "[Trash Info]\nPath=%s\nDeletionDate=%s\n", enc, when); fclose(f); }
        free(enc);
    }
    free(files); free(info); free(dest); free(infodest); free(abs);
    return err;
}

// Deletes a NUL separated list. Non-permanent goes to the freedesktop Trash.
uint32_t vein_delete(const uint8_t *list, size_t n, uint32_t permanent) {
    for (size_t i = 0; i < n;) {
        size_t len = 0;
        while (i + len < n && list[i + len]) len++;
        char *p = dup_range(list + i, len);
        uint32_t err;
        if (!p) return ENOMEM;
        err = permanent ? remove_tree(p) : trash_one(p);
        free(p);
        if (err) return err;
        i += len + 1;
    }
    return 0;
}

// ---------------------------------------------------------------- external helpers (fork/exec, no shell)

// Runs argv with `input` on stdin, captures stdout into a Blob (NULL out = discard). Returns exit status or -1.
static int run_capture(char *const argv[], const char *input, Blob **out) {
    int inpipe[2] = {-1, -1}, outpipe[2] = {-1, -1};
    if (input && pipe(inpipe) != 0) return -1;
    if (out && pipe(outpipe) != 0) return -1;
    pid_t pid = fork();
    if (pid < 0) return -1;
    if (pid == 0) {
        if (input) { dup2(inpipe[0], 0); close(inpipe[0]); close(inpipe[1]); }
        if (out) { dup2(outpipe[1], 1); close(outpipe[0]); close(outpipe[1]); }
        int devnull = open("/dev/null", O_WRONLY);
        if (devnull >= 0) { if (!out) dup2(devnull, 1); dup2(devnull, 2); }
        execvp(argv[0], argv);
        _exit(127);
    }
    if (input) {
        close(inpipe[0]);
        size_t left = strlen(input);
        const char *p = input;
        while (left) { ssize_t w = write(inpipe[1], p, left); if (w <= 0) break; p += w; left -= (size_t)w; }
        close(inpipe[1]);
    }
    Blob *b = NULL;
    if (out) {
        close(outpipe[1]);
        b = blob_new();
        char buf[8192]; ssize_t r;
        while ((r = read(outpipe[0], buf, sizeof buf)) > 0) blob_put(b, buf, (size_t)r);
        close(outpipe[0]);
        *out = b;
    }
    int status = 0;
    if (waitpid(pid, &status, 0) < 0) return -1;
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

static void spawn_detached(char *const argv[]) {
    pid_t pid = fork();
    if (pid == 0) {
        setsid();
        int devnull = open("/dev/null", O_RDWR);
        if (devnull >= 0) { dup2(devnull, 0); dup2(devnull, 1); dup2(devnull, 2); }
        execvp(argv[0], argv);
        _exit(127);
    }
}

// Asks for one picture via zenity. Returns a blob with its path, or 0 when cancelled/unavailable.
uint64_t vein_pick_image(const uint8_t *words, size_t n) {
    (void)words; (void)n;
    char *const argv[] = {"zenity", "--file-selection", "--title=Choose a background image",
                          "--file-filter=Images | *.png *.jpg *.jpeg *.gif *.webp *.bmp *.svg *.qoi *.ppm *.tga *.tif *.tiff", NULL};
    Blob *b = NULL;
    if (run_capture(argv, NULL, &b) != 0 || !b || !b->len) { blob_drop(b); return 0; }
    blob_put(b, "", 1); // trailing NUL separator (zenity adds a newline we trim via Blood's tidy in use)
    // strip the trailing newline zenity prints before the separator we just added
    if (b->len >= 2 && b->data[b->len - 2] == '\n') { memmove(b->data + b->len - 2, b->data + b->len - 1, 1); b->len--; }
    return (uint64_t)(uintptr_t)b;
}

// verb: 0 open (xdg-open), 1 open with (xdg-open), 2 properties (open the containing folder).
uint32_t vein_open(const uint8_t *path, size_t n, uint32_t verb) {
    char *p = dup_range(path, n);
    if (!p) return ENOMEM;
    const char *target = p;
    char *dir = NULL;
    if (verb == 2) {
        struct stat st;
        if (stat(p, &st) == 0 && S_ISDIR(st.st_mode)) target = p;
        else {
            dir = strdup(p);
            char *slash = strrchr(dir, '/');
            if (slash && slash != dir) *slash = 0; else if (slash) slash[1] = 0;
            target = dir;
        }
    }
    char *const argv[] = {"xdg-open", (char *)target, NULL};
    pid_t pid = fork();
    uint32_t err = pid == 0 ? 0 : pid > 0 ? 0 : (uint32_t)errno;
    if (pid == 0) { setsid(); execvp(argv[0], argv); _exit(127); }
    if (pid < 0) err = (uint32_t)errno;
    free(dir); free(p);
    return err;
}

// ---------------------------------------------------------------- other programs, new files

// Starts a program in `dir` and leaves it to itself.
static uint32_t launch_in(const char *dir, char *const argv[]) {
    pid_t pid = fork();
    if (pid < 0) return (uint32_t)errno;
    if (pid == 0) {
        setsid();
        if (dir && chdir(dir) != 0) _exit(126);
        execvp(argv[0], argv);
        _exit(127);
    }
    return 0;
}

uint32_t vein_terminal(const uint8_t *dir, size_t n) {
    char *d = dup_range(dir, n);
    if (!d) return ENOMEM;
    const char *own = getenv("TERMINAL");
    char *const argv[] = {(char *)(own && *own ? own : "xdg-terminal-exec"), NULL};
    uint32_t err = launch_in(d, argv);
    free(d);
    return err;
}

uint32_t vein_explorer(const uint8_t *path, size_t n) { return vein_open(path, n, 2); }

uint32_t vein_new_file(const uint8_t *path, size_t n) {
    char *p = dup_range(path, n);
    if (!p) return ENOMEM;
    int fd = open(p, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644);
    uint32_t err = fd < 0 ? (uint32_t)errno : 0;
    if (fd >= 0) close(fd);
    free(p);
    return err;
}

// ---------------------------------------------------------------- clipboard (text/uri-list)

static char *uri_for(const char *path) {
    // file:///abs/path with percent-encoding (per RFC 8089).
    char absbuf[PATH_MAX];
    const char *abs = path;
    char *joined = NULL;
    if (path[0] != '/') {
        if (!getcwd(absbuf, sizeof absbuf)) return NULL;
        joined = join2(absbuf, path);
        abs = joined;
    }
    Blob *b = blob_new();
    blob_put(b, "file://", 7);
    for (const unsigned char *s = (const unsigned char *)abs; *s; s++) {
        unsigned char c = *s;
        bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
                  c == '/' || c == '.' || c == '_' || c == '-' || c == '~';
        if (ok) blob_put(b, s, 1);
        else { char enc[4]; sprintf(enc, "%%%02X", c); blob_put(b, enc, 3); }
    }
    blob_put(b, "", 1);
    free(joined);
    char *out = (char *)b->data; free(b);
    return out;
}

uint32_t vein_clip_set(const uint8_t *list, size_t n, uint32_t cut) {
    Blob *b = blob_new();
    Blob *payload = blob_new();
    if (!b || !payload) return ENOMEM;
    if (cut) blob_put(payload, "cut\n", 4);
    for (size_t i = 0; i < n;) {
        size_t len = 0;
        while (i + len < n && list[i + len]) len++;
        char *p = dup_range(list + i, len);
        char *u = p ? uri_for(p) : NULL;
        if (u) { blob_put(payload, u, strlen(u)); blob_put(payload, "\r\n", 2); }
        free(p); free(u);
        i += len + 1;
    }
    blob_put(payload, "", 1);
    const char *type;
    char *wl_argv[] = {"wl-copy", "--type", NULL, NULL};
    char *const xc_argv[] = {"xclip", "-selection", "clipboard", "-t", "text/uri-list", NULL};
    int rc;
    if (getenv("WAYLAND_DISPLAY")) {
        wl_argv[2] = (char *)(cut ? "x-special/gnome-copied-files" : "text/uri-list");
        rc = run_capture(wl_argv, (char *)payload->data, NULL);
    } else {
        rc = run_capture(xc_argv, (char *)payload->data, NULL);
    }
    blob_drop(b); blob_drop(payload);
    return rc == 0 ? 0 : 1;
}

static int hexv(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }
static char *uri_decode(const char *line) {
    // file://host/path or file:///path -> /path ; percent-decode.
    const char *p = line;
    if (!strncmp(p, "file://", 7)) {
        p += 7;
        if (p[0] != '/') { while (*p && *p != '/') p++; } // drop host
    } else return NULL;
    Blob *b = blob_new();
    for (; *p && *p != '\r' && *p != '\n'; p++) {
        if (*p == '%' && hexv(p[1]) >= 0 && hexv(p[2]) >= 0) { char c = (char)(hexv(p[1]) * 16 + hexv(p[2])); blob_put(b, &c, 1); p += 2; }
        else blob_put(b, p, 1);
    }
    blob_put(b, "", 1);
    char *out = (char *)b->data; free(b);
    return out;
}
static void blob_add_paths(Blob *b, const char *text, bool skip_first_line) {
    const char *p = text;
    if (skip_first_line) { const char *nl = strchr(p, '\n'); if (!nl) return; p = nl + 1; }
    while (*p) {
        const char *eol = strchr(p, '\n');
        size_t linelen = eol ? (size_t)(eol - p) : strlen(p);
        char *line = malloc(linelen + 1);
        if (!line) return;
        memcpy(line, p, linelen); line[linelen] = 0;
        char *path = (line[0] && line[0] != '#') ? uri_decode(line) : NULL;
        if (path) { blob_puts(b, path); free(path); }
        free(line);
        if (!eol) break;
        p = eol + 1;
    }
}

// u8 cut, then the paths. 0 when the clipboard holds no files.
uint64_t vein_clip_get(void) {
    Blob *out = NULL;
    int cut = 0;
    bool have = false;
    if (getenv("WAYLAND_DISPLAY")) {
        Blob *g = NULL;
        char *const gargv[] = {"wl-paste", "--no-newline", "--type", "x-special/gnome-copied-files", NULL};
        if (run_capture(gargv, NULL, &g) == 0 && g && g->len) {
            blob_put(g, "", 1);
            cut = !strncmp((char *)g->data, "cut\n", 4) || !strncmp((char *)g->data, "cut\r\n", 5);
            out = blob_new();
            blob_add_paths(out, (char *)g->data, true);
            have = out && out->len > 1;
        }
        blob_drop(g);
        if (!have) {
            Blob *u = NULL;
            char *const uargv[] = {"wl-paste", "--no-newline", "--type", "text/uri-list", NULL};
            if (run_capture(uargv, NULL, &u) == 0 && u && u->len) {
                blob_put(u, "", 1);
                blob_drop(out);
                out = blob_new();
                blob_add_paths(out, (char *)u->data, false);
                have = out && out->len > 1;
            }
            blob_drop(u);
        }
    } else {
        Blob *u = NULL;
        char *const uargv[] = {"xclip", "-selection", "clipboard", "-o", "-t", "text/uri-list", NULL};
        if (run_capture(uargv, NULL, &u) == 0 && u && u->len) {
            blob_put(u, "", 1);
            out = blob_new();
            blob_add_paths(out, (char *)u->data, false);
            have = out && out->len > 1;
        }
        blob_drop(u);
    }
    if (!have) { blob_drop(out); return 0; }
    Blob *b = blob_new();
    uint8_t c = cut ? 1 : 0;
    blob_put(b, &c, 1);
    blob_put(b, out->data, out->len);
    blob_drop(out);
    return (uint64_t)(uintptr_t)b;
}

void vein_clip_clear(void) {
    if (getenv("WAYLAND_DISPLAY")) { char *const a[] = {"wl-copy", "--clear", NULL}; (void)run_capture(a, NULL, NULL); }
    else { char *const a[] = {"xclip", "-selection", "clipboard", "-i", "/dev/null", NULL}; (void)run_capture(a, NULL, NULL); }
}

// ---------------------------------------------------------------- drag and drop (unsupported by the Linux ui host)

uint32_t vein_drag_out(const uint8_t *list, size_t n) { (void)list; (void)n; return 1; }
uint32_t vein_drag_leaving(void) { return 0; }
void vein_drop_poll(int32_t *out, size_t n) { for (size_t i = 0; i < n && i < 4; i++) out[i] = 0; }
uint64_t vein_drop_take(void) { return 0; }
void vein_drop_allow(uint32_t ok) { (void)ok; }

// The Windows jump list has no Linux equivalent; favourites/recent live in Bookmarks in the sidebar.
uint64_t vein_jump(const uint8_t *favs, size_t fn, const uint8_t *recent, size_t rn, const uint8_t *words, size_t wn) { (void)words; (void)wn; (void)favs; (void)fn; (void)recent; (void)rn; return 0; }
void vein_caption(uint32_t light, uint32_t back, uint32_t text, uint32_t see) { (void)light; (void)back; (void)text; (void)see; }
uint64_t vein_monitor(void) { return 0; } // a Wayland window is not told where it is
void vein_opacity(uint32_t percent) { (void)percent; }
void vein_title_bar(uint32_t height, const int32_t *controls, uint64_t n) { (void)height; (void)controls; (void)n; }
uint32_t vein_accent(void) { return 0xd4213d; }

// Standing in for the Open dialog and being the default for folders are done through the registry
// on Windows. Here tools/install.sh sets the default, and there is no dialog to replace.
#define NOT_SUPPORTED 50u // ERR_NOT_SUPPORTED in native.blood
uint64_t vein_pick_request(void) { return 0; }
void vein_pick_place(uint64_t owner) { (void)owner; }
void vein_pick_end(uint32_t code, const uint8_t *answer, size_t n) { (void)code; (void)answer; (void)n; }
void vein_uploads_tidy(void) {}
uint32_t vein_clip_has_image(void) { return 0; }
uint64_t vein_clip_text(void) { return 0; }
uint64_t vein_clip_image(void) { return 0; }
uint64_t vein_snip(void) { return 0; }
uint64_t vein_fetch(const uint8_t *url, size_t n) { (void)url; (void)n; return 0; }
uint32_t vein_default_state(void) { return 0; }
uint32_t vein_default_set(uint32_t which, uint32_t on) { (void)which; (void)on; return NOT_SUPPORTED; }
void vein_default_refresh(void) {}
uint32_t vein_cli_set(uint32_t on) { (void)on; return NOT_SUPPORTED; }
uint32_t vein_elsewhere(const uint8_t *place, size_t n) { (void)place; (void)n; return 0; }

// ---------------------------------------------------------------- folder watching (inotify)

static int g_ino_fd = -1;
static int g_watch_wd[WATCH_SLOTS] = {-1, -1, -1};
static char *g_watch_path[WATCH_SLOTS];
static atomic_uint_least32_t g_watch_hits;
static pthread_t g_watch_thread;

#define WATCH_DRIVES 8u         // in step with native.blood
#define SERVERS_EVERY_MS 2000u  // how often to look whether a server came or went

// Something that changes when a server is connected or goes, which the list of mounts doesn't tell.
static int64_t servers_stamp(void) {
    char *dir = servers_dir();
    struct stat st;
    int64_t stamp = dir && stat(dir, &st) == 0 ? (int64_t)st.st_mtim.tv_sec * 1000000000 + st.st_mtim.tv_nsec + (int64_t)st.st_nlink : 0;
    free(dir);
    return stamp;
}

// Tells the window when a drive was mounted or taken off.
static void watch_drives(int mounts) {
    static uint64_t looked;
    static int64_t stamp;
    struct pollfd changed = {.fd = mounts, .events = POLLPRI};
    bool news = mounts >= 0 && poll(&changed, 1, 0) > 0;
    uint64_t now = now_ms();
    if (now - looked >= SERVERS_EVERY_MS) {
        int64_t last = stamp;
        stamp = servers_stamp();
        if (looked && stamp != last) news = true;
        looked = now;
    }
    if (!news) return;
    atomic_fetch_or(&g_watch_hits, WATCH_DRIVES);
    vein_wake();
}

static void *watch_main(void *arg) {
    (void)arg;
    char buf[8192];
    int mounts = open("/proc/self/mounts", O_RDONLY | O_CLOEXEC);
    while (!atomic_load(&g_quit)) {
        struct pollfd pfd = {.fd = g_ino_fd, .events = POLLIN};
        int r = poll(&pfd, 1, 200);
        watch_drives(mounts);
        if (r <= 0 || !(pfd.revents & POLLIN)) continue;
        ssize_t n = read(g_ino_fd, buf, sizeof buf);
        if (n <= 0) continue;
        uint64_t deadline = now_ms() + 150; // let a burst settle into one refresh
        for (;;) {
            for (ssize_t off = 0; off + (ssize_t)sizeof(struct inotify_event) <= n;) {
                struct inotify_event *ev = (struct inotify_event *)(buf + off);
                if (ev->wd == -1) atomic_fetch_or(&g_watch_hits, 0xFFFFFFFFu);
                else for (int i = 0; i < WATCH_SLOTS; i++)
                    if (g_watch_wd[i] == ev->wd) atomic_fetch_or(&g_watch_hits, 1u << i);
                off += sizeof(struct inotify_event) + ev->len;
            }
            vein_wake();
            if (now_ms() >= deadline) break;
            struct pollfd p2 = {.fd = g_ino_fd, .events = POLLIN};
            if (poll(&p2, 1, 50) <= 0 || !(p2.revents & POLLIN)) break;
            n = read(g_ino_fd, buf, sizeof buf);
            if (n <= 0) break;
            deadline = now_ms() + 150;
        }
    }
    if (mounts >= 0) close(mounts);
    return NULL;
}

void vein_watch(uint32_t slot, const uint8_t *path, size_t n) {
    if (slot >= WATCH_SLOTS || g_ino_fd < 0) return;
    char *p = n ? dup_range(path, n) : strdup("");
    if (!p) return;
    // The main loop re-asserts watches every frame; leave an unchanged one alone.
    if (g_watch_path[slot] && !strcmp(g_watch_path[slot], p)) { free(p); return; }
    if (g_watch_wd[slot] >= 0) { inotify_rm_watch(g_ino_fd, g_watch_wd[slot]); g_watch_wd[slot] = -1; }
    free(g_watch_path[slot]);
    g_watch_path[slot] = p;
    if (!n) return;
    g_watch_wd[slot] = inotify_add_watch(g_ino_fd, p,
        IN_CREATE | IN_DELETE | IN_MOVED_FROM | IN_MOVED_TO | IN_MODIFY | IN_ATTRIB | IN_DELETE_SELF | IN_MOVE_SELF);
}
uint32_t vein_watch_take(void) { return atomic_exchange(&g_watch_hits, 0); }

// The working directory as a blob (path plus its NUL), empty on failure.
uint64_t vein_cwd(void) {
    char buf[PATH_MAX];
    Blob *b = blob_new();
    if (b && getcwd(buf, sizeof buf)) blob_puts(b, buf);
    return (uint64_t)(uintptr_t)b;
}

// ---------------------------------------------------------------- hand-off socket (one window per launch group)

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
static int connect_socket(const char *sp) {
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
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
        int c = accept4(g_listen_fd, NULL, NULL, SOCK_CLOEXEC);
        if (c < 0) continue;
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

// Gives a folder to the window that is already open. Returns 0 when there is none to take it.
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

// ---------------------------------------------------------------- updates

// 'F' and a result, or 'E' and why there is none.
static uint64_t update_reply(char kind, const char *text) {
    Blob *b = blob_new();
    if (!b) return 0;
    blob_put(b, &kind, 1);
    blob_put(b, text, strlen(text) + 1);
    return (uint64_t)(uintptr_t)b;
}

// The newest release's tag, read from where `releases/latest` redirects to.
uint64_t vein_update_check(void) {
    char *const argv[] = {"curl", "-fsSIL", "--max-time", "20", "-o", "/dev/null", "-w", "%{url_effective}",
                          "https://github.com/davidsmorais/vein/releases/latest", NULL};
    Blob *b = NULL;
    uint64_t out = 0;
    if (run_capture(argv, NULL, &b) == 0 && b && b->len) {
        blob_put(b, "", 1);
        const char *tag = strstr((const char *)b->data, "/releases/tag/");
        if (tag) out = update_reply('F', tag + strlen("/releases/tag/"));
    }
    blob_drop(b);
    return out ? out : update_reply('E', "GitHub could not be reached.");
}

// The package manager owns the program here, so it is only ever checked for.
uint32_t vein_update_can(void) { return 0; }
uint64_t vein_update_install(const uint8_t *version, size_t n) { (void)version; (void)n; return update_reply('E', "Update Omavein with your package manager."); }
uint32_t vein_update_restart(void) { return NOT_SUPPORTED; }
void vein_update_settle(void) {}

// ---------------------------------------------------------------- folders of other computers

// In step with `NetKind` in src/network/address.blood and `net_connect` in src/workers/network_lane.blood.
enum { NET_SHARE, NET_SSH, NET_FTP, NET_KINDS };
enum { NET_READY, NET_STOPPED, NET_STRANGER, NET_REFUSED };

static const char *const NET_SCHEMES[NET_KINDS] = {"smb", "sftp", "ftp"};

static bool on_path(const char *program) {
    char *all = strdup(env_or("PATH", "/usr/bin")), *rest = NULL;
    bool found = false;
    for (char *dir = all ? strtok_r(all, ":", &rest) : NULL; dir && !found; dir = strtok_r(NULL, ":", &rest)) {
        char *path = join2(dir, program);
        found = path && access(path, X_OK) == 0;
        free(path);
    }
    free(all);
    return found;
}

// One bit for each kind that the desktop has a helper for.
uint32_t vein_net_kinds(void) {
    static const char *const DIRS[] = {"/usr/lib/gvfs", "/usr/libexec", "/usr/libexec/gvfs"};
    uint32_t kinds = 0;
    if (!on_path("gio") || !on_path("zenity")) return 0;
    for (int k = 0; k < NET_KINDS; k++) {
        for (size_t d = 0; d < sizeof DIRS / sizeof DIRS[0]; d++) {
            char path[96];
            snprintf(path, sizeof path, "%s/gvfsd-%s", DIRS[d], NET_SCHEMES[k]);
            if (access(path, X_OK) == 0) kinds |= 1u << k;
        }
    }
    return kinds;
}

static uint64_t net_answer(uint32_t outcome, uint32_t code, const char *text) {
    Blob *b = blob_new();
    if (!b) return 0;
    blob_put(b, &outcome, 4);
    blob_put(b, &code, 4);
    blob_puts(b, text);
    return (uint64_t)(uintptr_t)b;
}

// Adds `text` the way addresses need it, where only plain letters, digits and slashes stay as they are.
static void add_escaped(Blob *b, const char *text) {
    for (const unsigned char *p = (const unsigned char *)text; *p; p++) {
        bool plain = (*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9') || strchr("-._~/", *p);
        char hex[4];
        if (plain) blob_put(b, p, 1); else { snprintf(hex, sizeof hex, "%%%02X", *p); blob_put(b, hex, 3); }
    }
}

// `sftp://user@host:22/folder`, or NULL without memory.
static char *net_address(uint32_t kind, const char *host, const char *port, const char *user, const char *path) {
    Blob *b = blob_new();
    if (!b) return NULL;
    bool colons = strchr(host, ':') != NULL;
    blob_put(b, NET_SCHEMES[kind], strlen(NET_SCHEMES[kind]));
    blob_put(b, "://", 3);
    if (*user) { add_escaped(b, user); blob_put(b, "@", 1); }
    if (colons) blob_put(b, "[", 1);
    blob_put(b, host, strlen(host));
    if (colons) blob_put(b, "]", 1);
    if (*port) { blob_put(b, ":", 1); blob_put(b, port, strlen(port)); }
    blob_put(b, "/", 1);
    add_escaped(b, *path == '/' ? path + 1 : path);
    blob_put(b, "", 1);
    char *out = (char *)b->data;
    free(b);
    return out;
}

// Whether ssh knows the server. One it has never seen is trusted once with ssh itself, which shows
// its key and writes it down.
static bool host_known(const char *host, const char *port) {
    char name[300];
    snprintf(name, sizeof name, *port && strcmp(port, "22") ? "[%s]:%s" : "%s", host, port);
    char *const argv[] = {"ssh-keygen", "-F", name, NULL};
    Blob *out = NULL;
    bool known = run_capture(argv, NULL, &out) == 0;
    blob_drop(out);
    return known;
}

// The folder a connected server is shown as, or NULL.
static char *local_folder(const char *address) {
    char *const argv[] = {"gio", "info", "-a", "standard::name", (char *)address, NULL};
    Blob *out = NULL;
    char *found = NULL;
    if (run_capture(argv, NULL, &out) == 0 && out) {
        blob_put(out, "", 1);
        char *line = strstr((char *)out->data, "local path: ");
        if (line) { line += 12; line[strcspn(line, "\n")] = 0; found = strdup(line); }
    }
    blob_drop(out);
    return found;
}

// See vein_net_connect in win/network/connect.c for what it gets and answers.
uint64_t vein_net_connect(uint32_t kind, const uint8_t *request, size_t n) {
    enum { HOST, PORT, USER, PATH, TRUSTED, TITLE, MESSAGE, FIELDS };
    char *all = dup_range(request, n), *field[FIELDS];
    if (!all || kind >= NET_KINDS) { free(all); return net_answer(NET_REFUSED, ENOMEM, ""); }
    char *at = all;
    for (int i = 0; i < FIELDS; i++) { field[i] = at < all + n ? at : all + n; at += strlen(field[i]) + 1; }
    if (kind == NET_SSH && !host_known(field[HOST], field[PORT])) {
        free(all);
        return net_answer(NET_REFUSED, 0, "unknown host: connect once with ssh");
    }
    char *const ask[] = {"zenity", "--password", "--title", field[TITLE], NULL};
    Blob *password = NULL;
    int asked = run_capture(ask, NULL, &password);
    char *address = net_address(kind, field[HOST], field[PORT], field[USER], field[PATH]);
    uint64_t answer = net_answer(NET_STOPPED, 0, "");
    if (asked == 0 && password && address) {
        blob_put(password, "", 1);
        char *const mount[] = {"gio", "mount", address, NULL};
        int failed = run_capture(mount, (char *)password->data, NULL);
        char *folder = local_folder(address);
        blob_drop((Blob *)(uintptr_t)answer);
        answer = folder ? net_answer(NET_READY, 0, folder) : net_answer(NET_REFUSED, 0, failed ? "permission denied" : "not found");
        free(folder);
    }
    if (password && password->data) explicit_bzero(password->data, password->len);
    blob_drop(password);
    free(address);
    free(all);
    return answer;
}

uint32_t vein_net_disconnect(const uint8_t *path, size_t n) {
    char *p = dup_range(path, n);
    if (!p) return ENOMEM;
    char *const argv[] = {"gio", "mount", "-u", p, NULL};
    int failed = run_capture(argv, NULL, NULL);
    free(p);
    return failed ? EBUSY : 0;
}

// ---------------------------------------------------------------- lifetime

uint32_t vein_start(uint64_t host) {
    g_host = host;
    if (!host) return 1;
    atomic_store(&g_quit, 0);
    g_ino_fd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    if (g_ino_fd >= 0) pthread_create(&g_watch_thread, NULL, watch_main, NULL);
    // Claim the hand-off socket. If another VeinExplorer already owns it, this window is a second one.
    char *sp = socket_path();
    if (sp) {
        int probe = connect_socket(sp);
        if (probe >= 0) close(probe);
        else {
            unlink(sp); // stale socket from a crashed instance
            int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
            struct sockaddr_un sa = {.sun_family = AF_UNIX};
            if (fd >= 0 && strlen(sp) < sizeof sa.sun_path) {
                strcpy(sa.sun_path, sp);
                if (bind(fd, (struct sockaddr *)&sa, sizeof sa) == 0 && listen(fd, 4) == 0) {
                    g_listen_fd = fd;
                    pthread_create(&g_inbox_thread, NULL, inbox_main, NULL);
                } else close(fd);
            } else if (fd >= 0) close(fd);
        }
        free(sp);
    }
    return 0;
}

void vein_stop(void) {
    atomic_store(&g_quit, 1);
    g_host = 0;
    if (g_listen_fd >= 0) { close(g_listen_fd); g_listen_fd = -1; char *sp = socket_path(); if (sp) { unlink(sp); free(sp); } }
    if (g_ino_fd >= 0) { pthread_join(g_watch_thread, NULL); close(g_ino_fd); g_ino_fd = -1; }
}

// ---------------------------------------------------------------- not here yet

// Zero says there is no faster way than file by file, which the Blood side then takes.
uint64_t vein_copy_tree(const uint8_t *from, size_t fn, const uint8_t *to, size_t tn) { (void)from; (void)fn; (void)to; (void)tn; return 0; }
uint64_t vein_copy_files(const uint8_t *pairs, size_t n) { (void)pairs; (void)n; return 0; }
uint64_t vein_erase(const uint8_t *list, size_t n) { (void)list; (void)n; return 0; }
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
// There is no index here: a search of everything walks from `/`.
uint64_t vein_file_icon(const uint8_t *path, size_t n, uint32_t px, uint32_t own) { (void)path; (void)n; (void)px; (void)own; return 0; }
uint64_t vein_index_open(void) { return 0; }
void vein_index_close(uint64_t h) { (void)h; }
void vein_index_forget(void) {}
uint32_t vein_index_growing(uint64_t h) { (void)h; return 0; }
uint64_t vein_index_find(uint64_t h, const uint8_t *needle, size_t n, uint32_t hidden, uint32_t most, uint64_t *at) { (void)h; (void)needle; (void)n; (void)hidden; (void)most; (void)at; return 0; }
uint32_t vein_size_turn(void) { return 0; }
void vein_size_stop(void) {}
uint64_t vein_folder_size(const uint8_t *path, size_t n, uint32_t turn) { (void)path; (void)n; (void)turn; return UINT64_MAX; }
uint64_t vein_bin_put(const uint8_t *list, size_t n) { (void)list; (void)n; return 0; }
uint64_t vein_bin_list(void) { return 0; }
uint32_t vein_bin_restore(const uint8_t *kept, size_t kn, const uint8_t *to, size_t tn) { (void)kept; (void)kn; (void)to; (void)tn; return ENOTSUP; }
uint64_t vein_bin_erase(const uint8_t *list, size_t n) { (void)list; (void)n; return 0; }
uint32_t vein_bin_empty(void) { return ENOTSUP; }
void vein_shell_ask(const uint8_t *list, size_t n, uint32_t how) { (void)list; (void)n; (void)how; }
uint64_t vein_shell_take(void) { return 0; }
void vein_shell_run(uint32_t id) { (void)id; }
void vein_shell_end(void) {}
