// Tells if there is a newer release.
#include "posix.h"
#include <string.h>

// 'F' and a result, or 'E' and the reason why there is no result.
uint64_t update_reply(char kind, const char *text) {
    Blob *b = blob_new();
    if (!b) return 0;
    blob_put(b, &kind, 1);
    blob_put(b, text, strlen(text) + 1);
    return (uint64_t)(uintptr_t)b;
}

// The tag of the newest release, from the address that `releases/latest` redirects to.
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
    return out ? out : update_reply('E', "Cannot connect to GitHub.");
}
