// Deleting to the Trash, and bringing back what was just deleted.
#import "../core/vein_mac.h"
#include <errno.h>

uint32_t vein_move(const uint8_t *from, size_t fn, const uint8_t *to, size_t tn);

static NSURL *to_trash(NSURL *file, NSError **error) {
    NSURL *kept = nil;
    return [NSFileManager.defaultManager trashItemAtURL:file resultingItemURL:&kept error:error] ? kept : nil;
}

// Returns, for each path of a NUL separated list that went, where it was and where it lies now.
// The rest is still there for `vein_delete`.
uint64_t vein_bin_put(const uint8_t *list, size_t n) {
    @autoreleasepool {
        Blob *out = blob_new();
        for (NSURL *file in out ? urls_of(list, n) : @[]) {
            NSURL *kept = to_trash(file, NULL);
            if (!kept) continue;
            blob_put_path(out, file);
            blob_put_path(out, kept);
        }
        return handle_of(out);
    }
}

// Puts `kept`, a path from `vein_bin_put`, at `to`, which must not exist.
uint32_t vein_bin_restore(const uint8_t *kept, size_t kn, const uint8_t *to, size_t tn) { return vein_move(kept, kn, to, tn); }

// Deletes a NUL separated list, and stops at the first problem.
uint32_t vein_delete(const uint8_t *list, size_t n, uint32_t permanent) {
    @autoreleasepool {
        for (NSURL *file in urls_of(list, n)) {
            NSError *error = nil;
            if (permanent) {
                uint32_t code = remove_tree(file.fileSystemRepresentation);
                if (code) return code;
            } else if (!to_trash(file, &error) && error) return code_of(error);
        }
        return 0;
    }
}
