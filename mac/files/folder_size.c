// How much a folder holds.
#include "../../posix/posix.h"
#include <fts.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/stat.h>

// In step with src/workers/size_lane.blood.
#define SIZE_UNKNOWN UINT64_MAX
#define SIZE_STOPPED (UINT64_MAX - 1)

static atomic_uint_least32_t g_turn;

// The turn to hand to `vein_folder_size`. Ask for it before looking at what there is to do.
uint32_t vein_size_turn(void) { return atomic_load(&g_turn); }

// Ends the size being worked out, and any other of this turn.
void vein_size_stop(void) { atomic_fetch_add(&g_turn, 1); }

static bool is_within(const char *path, const char *folder) {
    size_t n = strlen(folder);
    return !strncmp(path, folder, n) && (path[n] == '/' || !path[n] || (n && folder[n - 1] == '/'));
}

// macOS asks the user before a program looks into these. That question should come from opening
// one, not from a size in a list.
static bool is_guarded(const char *path) {
    static const char *const NAMES[] = {"Desktop", "Documents", "Downloads", "Library", "Movies", "Music", "Pictures"};
    char *home = home_dir();
    bool guarded = home && is_within(home, path);
    for (size_t i = 0; home && i < sizeof NAMES / sizeof NAMES[0]; i++) {
        char *folder = join2(home, NAMES[i]);
        guarded = guarded || (folder && !strcmp(path, folder));
        free(folder);
    }
    free(home);
    return guarded;
}

static bool is_local(const char *path) { struct statfs fs; return statfs(path, &fs) == 0 && (fs.f_flags & MNT_LOCAL); }

static uint64_t tree_size(char *path, uint32_t mine) {
    char *roots[] = {path, NULL};
    FTS *walk = fts_open(roots, FTS_PHYSICAL | FTS_NOCHDIR | FTS_XDEV, NULL);
    if (!walk) return SIZE_UNKNOWN;
    uint64_t bytes = 0;
    for (FTSENT *e; (e = fts_read(walk));) {
        if (atomic_load(&g_turn) != mine) { bytes = SIZE_STOPPED; break; }
        if (e->fts_info == FTS_F) bytes += (uint64_t)e->fts_statp->st_size;
    }
    fts_close(walk);
    return bytes;
}

// Bytes in the files below `path`. Folders on the network are left alone: walking them is slow for everyone.
uint64_t vein_folder_size(const uint8_t *path, size_t n, uint32_t mine) {
    char *p = dup_range(path, n);
    struct stat st;
    bool ours = p && lstat(p, &st) == 0 && S_ISDIR(st.st_mode) && is_local(p) && !is_guarded(p);
    uint64_t bytes = ours ? tree_size(p, mine) : SIZE_UNKNOWN;
    free(p);
    return bytes;
}
