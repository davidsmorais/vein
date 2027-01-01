// The functions that VeinExplorer uses only on Linux. The folder posix/ contains the code that Linux
// shares with macOS. The records:
// - places/drives:   pairs with a NUL between them (drives: u64 total, u64 free, u64 kind, path NUL,
//   label NUL)
// - clipboard blob:  u8 cut, then the paths with a NUL between them (freedesktop text/uri-list through
//   wl-copy)
// - trash:           the freedesktop Trash spec (~/.local/share/Trash) for deletes that are not
//   permanent
// - watches:         inotify, one wd for each slot
// Drag and drop to and from other programs and the Windows jump list have no equivalent here.
// The Linux host of Blood ui does not give a data-device/DnD, so those entry points do nothing.
// The internal drag from pane to pane is pure Blood and operates as on Windows.
#include "../posix/posix.h"
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <mntent.h>
#include <poll.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <sys/inotify.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/sysmacros.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <dirent.h>

static atomic_int g_quit;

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

// The data about each drive. It must agree with `read_drives` in src/workers/errand_lane.blood.

static bool is_network_system(const char *type) {
    static const char *const TYPES[] = {"nfs", "nfs4", "cifs", "smb3", "fuse.sshfs", "fuse.rclone", "fuse.curlftpfs", "davfs", "fuse.davfs2"};
    for (size_t i = 0; i < sizeof TYPES / sizeof TYPES[0]; i++) if (!strcmp(type, TYPES[i])) return true;
    return false;
}

// Tells if the user can disconnect the drive with this device number. For a partition, the
// answer
// is in the drive that contains it, which is the folder above the partition.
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
    // The desktop mounts connected drives below these two folders, also when a drive does not identify itself as removable.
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

// The folder where the desktop shows the connected servers, with one folder for each server.
static char *servers_dir(void) {
    char path[64];
    snprintf(path, sizeof path, "/run/user/%u/gvfs", (unsigned)getuid());
    return strdup(path);
}

// A folder there has a name such as `sftp:host=example.org,user=me`. The user knows the server by its host.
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

// Records: u64 total, u64 free, u64 kind, path NUL, label NUL. The mount points that statvfs accepts, without duplicates.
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
        add_done((uint64_t)r);
        if (vein_cancelled()) { err = ERR_CANCELLED; break; }
    }
    if (!err && r < 0) err = (uint32_t)errno;
    close(in);
    if (close(out) != 0 && !err) err = (uint32_t)errno;
    if (err) unlink(to); // never leave a partial file
    return !err && work_rule(RULE_VERIFY) ? verify_copy(from, to) : err;
}

// Never overwrites a file. A canceled copy does not leave a partial file.
uint32_t vein_copy_file(const uint8_t *from, size_t fn, const uint8_t *to, size_t tn) {
    char *f = dup_range(from, fn), *t = dup_range(to, tn);
    uint32_t err = (f && t) ? copy_one(f, t) : ENOMEM;
    free(f); free(t);
    return err;
}

// rename(2) that refuses to overwrite, which rename(2) alone does not do. EXDEV stays EXDEV, so that the caller copies the file instead.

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
        if (vein_cancelled()) { err = ERR_CANCELLED; break; }
    }
    closedir(d);
    return err;
}

// The freedesktop Trash: moves the file into $XDG_DATA_HOME/Trash and adds a .trashinfo file.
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
// If the caller gives `kept`, it gets the new path of the file. The caller must free it.
static uint32_t trash_one(const char *path, char **kept) {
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
    if (kept && !err) { *kept = dest; dest = NULL; }
    free(files); free(info); free(dest); free(infodest); free(abs);
    return err;
}

// Moves a NUL separated list of paths to the Trash. For each path that moved, returns the old path
// and the new path.
// The other files are still in their folders for `vein_delete`.
uint64_t vein_bin_put(const uint8_t *list, size_t n) {
    Blob *out = blob_new();
    for (size_t i = 0; out && i < n;) {
        size_t len = strnlen((const char *)list + i, n - i);
        char *path = dup_range(list + i, len), *kept = NULL;
        if (path && trash_one(path, &kept) == 0) { blob_puts(out, path); blob_puts(out, kept); }
        free(path); free(kept);
        i += len + 1;
    }
    return (uint64_t)(uintptr_t)out;
}

// Removes the record of the original path of a file when the file is no longer in the Trash.
static void drop_trash_info(const char *kept) {
    const char *name = strrchr(kept, '/');
    char file[NAME_MAX + 40];
    snprintf(file, sizeof file, "%s.trashinfo", name ? name + 1 : kept);
    char *info = trash_dir("info"), *path = info ? join2(info, file) : NULL;
    if (path) unlink(path);
    free(info); free(path);
}

uint32_t vein_move(const uint8_t *from, size_t fn, const uint8_t *to, size_t tn); // posix/file_ops.c

// Moves `kept`, a path from `vein_bin_put`, to `to`, which must not exist.
uint32_t vein_bin_restore(const uint8_t *kept, size_t kn, const uint8_t *to, size_t tn) {
    char *from = dup_range(kept, kn), *dest = dup_range(to, tn);
    uint32_t err = from && dest ? vein_move(kept, kn, to, tn) : ENOMEM;
    if (err == EXDEV) { err = copy_tree(from, dest); if (!err) err = remove_tree(from); }
    if (!err) drop_trash_info(from);
    free(from); free(dest);
    return err;
}

// Deletes a NUL separated list. If the delete is not permanent, the files go to the freedesktop Trash.
uint32_t vein_delete(const uint8_t *list, size_t n, uint32_t permanent) {
    for (size_t i = 0; i < n;) {
        size_t len = 0;
        while (i + len < n && list[i + len]) len++;
        char *p = dup_range(list + i, len);
        uint32_t err;
        if (!p) return ENOMEM;
        err = permanent ? remove_tree(p) : trash_one(p, NULL);
        free(p);
        if (err) return err;
        i += len + 1;
    }
    return 0;
}

// Asks the user for one picture with zenity. Returns a blob with its path, or 0 when the user cancels or zenity is not available.
uint64_t vein_pick_image(const uint8_t *words, size_t n) {
    (void)words; (void)n;
    char *const argv[] = {"zenity", "--file-selection", "--title=Select a background image",
                          "--file-filter=Images | *.png *.jpg *.jpeg *.gif *.webp *.bmp *.svg *.qoi *.ppm *.tga *.tif *.tiff", NULL};
    Blob *b = NULL;
    if (run_capture(argv, NULL, &b) != 0 || !b || !b->len) { blob_drop(b); return 0; }
    blob_put(b, "", 1); // NUL separator at the end (zenity adds a newline, and Blood's tidy trims it at use)
    // remove the newline that zenity writes before the separator above
    if (b->len >= 2 && b->data[b->len - 2] == '\n') { memmove(b->data + b->len - 2, b->data + b->len - 1, 1); b->len--; }
    return (uint64_t)(uintptr_t)b;
}

// verb: 0 open (xdg-open), 1 open with (xdg-open), 2 properties (open the folder that contains the file).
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

// ---------------------------------------------------------------- clipboard (text/uri-list)

static char *uri_for(const char *path) {
    // file:///abs/path with percent-encoding (RFC 8089).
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
    // Changes file://host/path or file:///path to /path and decodes the percent-encoding.
    const char *p = line;
    if (!strncmp(p, "file://", 7)) {
        p += 7;
        if (p[0] != '/') { while (*p && *p != '/') p++; } // remove the host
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

// u8 cut, then the paths. 0 when the clipboard contains no files.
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

// The Windows jump list has no Linux equivalent. Favorites and recent folders are in Bookmarks in the sidebar.
uint64_t vein_jump(const uint8_t *favs, size_t fn, const uint8_t *recent, size_t rn, const uint8_t *words, size_t wn) { (void)words; (void)wn; (void)favs; (void)fn; (void)recent; (void)rn; return 0; }
void vein_caption(uint32_t light, uint32_t back, uint32_t text, uint32_t see) { (void)light; (void)back; (void)text; (void)see; }
uint64_t vein_monitor(void) { return 0; } // Wayland does not tell a window its position
uint32_t vein_window_frame(int32_t *out, uint64_t n) { (void)out; (void)n; return 0; }
void vein_window_show(const int32_t *frame, uint64_t n) { (void)frame; (void)n; }
void vein_opacity(uint32_t percent) { (void)percent; }
void vein_title_bar(uint32_t height, const int32_t *controls, uint64_t n) { (void)height; (void)controls; (void)n; }
uint32_t vein_accent(void) { return 0xd4213d; }
uint32_t vein_system_colors(uint32_t *out, size_t n) { (void)out; (void)n; return 0; }
void vein_menu_bar(const uint8_t *words, size_t n) { (void)words; (void)n; }

// On Windows, the registry lets the program replace the Open dialog and become the default program
// for folders.
// Here tools/install.sh sets the default program, and there is no dialog to replace.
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
uint64_t vein_system_setup(void) { return 0; }
uint32_t vein_default_set(uint32_t which, uint32_t on) { (void)which; (void)on; return NOT_SUPPORTED; }
void vein_default_refresh(void) {}
void vein_default_leave(void) {}
uint32_t vein_cli_set(uint32_t on) { (void)on; return NOT_SUPPORTED; }
uint32_t vein_elsewhere(const uint8_t *place, size_t n) { (void)place; (void)n; return 0; }

// ---------------------------------------------------------------- folder watches (inotify)

static int g_ino_fd = -1;
static int g_watch_wd[WATCH_SLOTS] = {-1, -1, -1};
static char *g_watch_path[WATCH_SLOTS];
static atomic_uint_least32_t g_watch_hits;
static pthread_t g_watch_thread;

#define SERVERS_EVERY_MS 2000u  // the time between two examinations of the connected servers

// A value that changes when a server connects or disconnects. The list of mounts does not show this change.
static int64_t servers_stamp(void) {
    char *dir = servers_dir();
    struct stat st;
    int64_t stamp = dir && stat(dir, &st) == 0 ? (int64_t)st.st_mtim.tv_sec * 1000000000 + st.st_mtim.tv_nsec + (int64_t)st.st_nlink : 0;
    free(dir);
    return stamp;
}

// Tells the window when a drive is mounted or unmounted.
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
        uint64_t deadline = now_ms() + 150; // wait for a group of events to end, then refresh one time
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
    // The main loop sets the watches again in each frame. Do not touch a watch that did not change.
    if (g_watch_path[slot] && !strcmp(g_watch_path[slot], p)) { free(p); return; }
    if (g_watch_wd[slot] >= 0) { inotify_rm_watch(g_ino_fd, g_watch_wd[slot]); g_watch_wd[slot] = -1; }
    free(g_watch_path[slot]);
    g_watch_path[slot] = p;
    if (!n) return;
    g_watch_wd[slot] = inotify_add_watch(g_ino_fd, p,
        IN_CREATE | IN_DELETE | IN_MOVED_FROM | IN_MOVED_TO | IN_MODIFY | IN_ATTRIB | IN_DELETE_SELF | IN_MOVE_SELF);
}
uint32_t vein_watch_take(void) { return atomic_exchange(&g_watch_hits, 0); }

// ---------------------------------------------------------------- updates

// The package manager controls the program here, so the program only looks for a new version.
uint32_t vein_update_can(void) { return 0; }
uint64_t vein_update_install(const uint8_t *version, size_t n) { (void)version; (void)n; return update_reply('E', "Update Omavein with your package manager."); }
uint32_t vein_update_restart(void) { return NOT_SUPPORTED; }
void vein_update_settle(void) {}

// ---------------------------------------------------------------- folders of other computers

// Must agree with `NetKind` in src/network/address.blood and `net_connect` in src/workers/network_lane.blood.
enum { NET_SHARE, NET_SSH, NET_DAV, NET_FTP, NET_KINDS };
enum { NET_READY, NET_STOPPED, NET_STRANGER, NET_REFUSED };

static const char *const NET_SCHEMES[NET_KINDS] = {"smb", "sftp", "davs", "ftp"};

// The program that connects to the servers of each kind.
static const char *const NET_HELPERS[NET_KINDS] = {"gvfsd-smb", "gvfsd-sftp", "gvfsd-dav", "gvfsd-ftp"};

// A bit next to the bits of the kinds: this computer can keep passwords.
#define NET_KEEPS_PASSWORDS 256u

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

// One bit for each kind that has a helper in the desktop.
uint32_t vein_net_kinds(void) {
    static const char *const DIRS[] = {"/usr/lib/gvfs", "/usr/libexec", "/usr/libexec/gvfs"};
    uint32_t kinds = 0;
    if (!on_path("gio")) return 0;
    if (on_path("secret-tool")) kinds |= NET_KEEPS_PASSWORDS;
    for (int k = 0; k < NET_KINDS; k++) {
        for (size_t d = 0; d < sizeof DIRS / sizeof DIRS[0]; d++) {
            char path[96];
            snprintf(path, sizeof path, "%s/%s", DIRS[d], NET_HELPERS[k]);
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

// Adds `text` in the form that addresses use. Only plain letters, digits, slashes and the marks - . _ ~ stay the same.
static void add_escaped(Blob *b, const char *text) {
    for (const unsigned char *p = (const unsigned char *)text; *p; p++) {
        bool plain = (*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9') || strchr("-._~/", *p);
        char hex[4];
        if (plain) blob_put(b, p, 1); else { snprintf(hex, sizeof hex, "%%%02X", *p); blob_put(b, hex, 3); }
    }
}

// `sftp://user@host:22/folder`, or NULL when there is no memory.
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

// Tells if ssh knows the server. The user must accept a new server one time with ssh itself, which
// shows
// the key of the server and records it.
static bool host_known(const char *host, const char *port) {
    char name[300];
    snprintf(name, sizeof name, *port && strcmp(port, "22") ? "[%s]:%s" : "%s", host, port);
    char *const argv[] = {"ssh-keygen", "-F", name, NULL};
    Blob *out = NULL;
    bool known = run_capture(argv, NULL, &out) == 0;
    blob_drop(out);
    return known;
}

// The folder that shows a connected server, or NULL.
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

// The password that the system keeps for an address, or NULL.
static Blob *kept_password(const char *address) {
    char *const argv[] = {"secret-tool", "lookup", "service", "VeinExplorer", "address", (char *)address, NULL};
    Blob *found = NULL;
    if (run_capture(argv, NULL, &found) == 0 && found && found->len) return found;
    blob_drop(found);
    return NULL;
}

static void keep_password(const char *address, const char *password) {
    char *const argv[] = {"secret-tool", "store", "--label=VeinExplorer", "service", "VeinExplorer", "address", (char *)address, NULL};
    run_capture(argv, password, NULL);
}

// Mounts an address. Without a password, the SSH agent signs in, or the connection is anonymous.
static int mount_address(const char *address, const char *user, const char *password) {
    char *const named[] = {"gio", "mount", (char *)address, NULL};
    char *const nobody[] = {"gio", "mount", "-a", (char *)address, NULL};
    if (!*password) return run_capture(*user ? named : nobody, "\n", NULL);
    Blob *line = blob_new();
    if (!line) return ENOMEM;
    blob_put(line, password, strlen(password));
    blob_put(line, "\n", 2);
    int failed = run_capture(named, (char *)line->data, NULL);
    if (line->data) explicit_bzero(line->data, line->len);
    blob_drop(line);
    return failed;
}

// The data that the window sends. It must agree with `packed` in src/workers/network_lane.blood.
enum { HOST, PORT, USER, PATH, TRUSTED, LETTER, PASSWORD, KEY_FILE, REMEMBER, FIELDS };

// Points `field` to each text in a copy of the request. The caller must clear and free the copy.
static char *read_request(const uint8_t *request, size_t n, char *field[FIELDS]) {
    char *all = dup_range(request, n), *at = all;
    for (int i = 0; all && i < FIELDS; i++) { field[i] = at < all + n ? at : all + n; at += strlen(field[i]) + 1; }
    return all;
}

static void drop_request(char *all, size_t n) {
    if (all) explicit_bzero(all, n);
    free(all);
}

// See vein_net_connect in win/network/connect.c for its answers.
uint64_t vein_net_connect(uint32_t kind, const uint8_t *request, size_t n) {
    char *field[FIELDS], *all = kind < NET_KINDS ? read_request(request, n, field) : NULL;
    char *address = all ? net_address(kind, field[HOST], field[PORT], field[USER], field[PATH]) : NULL;
    uint64_t answer = 0;
    if (!address) answer = net_answer(NET_REFUSED, ENOMEM, "");
    else if (kind == NET_SSH && !host_known(field[HOST], field[PORT])) answer = net_answer(NET_REFUSED, 0, "unknown host: connect once with ssh");
    else {
        bool typed = *field[PASSWORD];
        Blob *kept = typed ? NULL : kept_password(address);
        if (kept) blob_put(kept, "", 1);
        int failed = mount_address(address, field[USER], kept ? (char *)kept->data : field[PASSWORD]);
        if (kept && kept->data) explicit_bzero(kept->data, kept->len);
        blob_drop(kept);
        char *folder = local_folder(address);
        // Keep a password only if it was correct.
        if (folder && typed && *field[REMEMBER]) keep_password(address, field[PASSWORD]);
        answer = folder ? net_answer(NET_READY, 0, folder) : net_answer(NET_REFUSED, 0, failed ? "permission denied" : "not found");
        free(folder);
    }
    free(address);
    drop_request(all, n);
    return answer;
}

void vein_net_forget(uint32_t kind, const uint8_t *request, size_t n) {
    char *field[FIELDS], *all = kind < NET_KINDS ? read_request(request, n, field) : NULL;
    char *address = all ? net_address(kind, field[HOST], field[PORT], field[USER], field[PATH]) : NULL;
    char *const argv[] = {"secret-tool", "clear", "service", "VeinExplorer", "address", address, NULL};
    if (address) run_capture(argv, NULL, NULL);
    free(address);
    drop_request(all, n);
}

// Only Windows has drive letters and its own dialog for network drives.
uint32_t vein_net_letters(void) { return 0; }
uint64_t vein_net_dialog(void) { return 0; }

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
    wake_start(host);
    if (!host) return 1;
    atomic_store(&g_quit, 0);
    g_ino_fd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    if (g_ino_fd >= 0) pthread_create(&g_watch_thread, NULL, watch_main, NULL);
    inbox_start();
    return 0;
}

void vein_stop(void) {
    atomic_store(&g_quit, 1);
    wake_start(0);
    inbox_stop();
    if (g_ino_fd >= 0) { pthread_join(g_watch_thread, NULL); close(g_ino_fd); g_ino_fd = -1; }
}

// ---------------------------------------------------------------- not here yet

// Zero tells that there is no method faster than one file at a time. The Blood code then uses that method.
uint64_t vein_copy_tree(const uint8_t *from, size_t fn, const uint8_t *to, size_t tn) { (void)from; (void)fn; (void)to; (void)tn; return 0; }
uint64_t vein_copy_files(const uint8_t *pairs, size_t n) { (void)pairs; (void)n; return 0; }
uint64_t vein_erase(const uint8_t *list, size_t n) { (void)list; (void)n; return 0; }
uint64_t vein_file_icon(const uint8_t *path, size_t n, uint32_t px, uint32_t own) { (void)path; (void)n; (void)px; (void)own; return 0; }
// There is no index here. A search of the whole computer goes through all the folders from `/`.
uint64_t vein_index_open(void) { return 0; }
void vein_index_close(uint64_t h) { (void)h; }
void vein_index_forget(void) {}
uint32_t vein_index_growing(uint64_t h) { (void)h; return 0; }
uint64_t vein_index_find(uint64_t h, const uint8_t *needle, size_t n, uint32_t hidden, uint32_t most, uint64_t *at) { (void)h; (void)needle; (void)n; (void)hidden; (void)most; (void)at; return 0; }
uint32_t vein_size_turn(void) { return 0; }
void vein_size_stop(void) {}
uint64_t vein_folder_size(const uint8_t *path, size_t n, uint32_t turn) { (void)path; (void)n; (void)turn; return UINT64_MAX; }
uint64_t vein_bin_list(void) { return 0; }
uint64_t vein_bin_erase(const uint8_t *list, size_t n) { (void)list; (void)n; return 0; }
uint32_t vein_bin_empty(void) { return ENOTSUP; }
void vein_shell_ask(const uint8_t *list, size_t n, uint32_t how) { (void)list; (void)n; (void)how; }
uint64_t vein_shell_take(void) { return 0; }
void vein_shell_run(uint32_t id) { (void)id; }
void vein_shell_end(void) {}
