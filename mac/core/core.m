// Text, errors, the window, and the start and the end of the other parts.
#import "vein_mac.h"
#include <errno.h>
#include <stdlib.h>
#include <string.h>

NSString *text_of(const uint8_t *s, size_t n) {
    return [[NSString alloc] initWithBytes:s length:n encoding:NSUTF8StringEncoding] ?: @"";
}

NSArray<NSString *> *texts_of(const uint8_t *list, size_t n) {
    NSMutableArray *out = [NSMutableArray array];
    for (size_t i = 0; i < n;) {
        size_t len = strnlen((const char *)list + i, n - i);
        [out addObject:text_of(list + i, len)];
        i += len + 1;
    }
    return out;
}

NSArray<NSURL *> *urls_of(const uint8_t *list, size_t n) {
    NSMutableArray *out = [NSMutableArray array];
    for (NSString *path in texts_of(list, n)) if (path.length) [out addObject:[NSURL fileURLWithPath:path]];
    return out;
}

void blob_put_path(Blob *b, NSURL *url) { blob_puts(b, url.fileSystemRepresentation); }

uint64_t handle_of(Blob *b) { return (uint64_t)(uintptr_t)b; }

uint32_t code_of(NSError *error) {
    for (NSError *e = error; e; e = e.userInfo[NSUnderlyingErrorKey])
        if ([e.domain isEqualToString:NSPOSIXErrorDomain]) return error_code((int)e.code);
    if (![error.domain isEqualToString:NSCocoaErrorDomain]) return EIO;
    switch (error.code) {
        case NSUserCancelledError: return ERR_CANCELLED;
        case NSFileNoSuchFileError: case NSFileReadNoSuchFileError: return ENOENT;
        case NSFileReadNoPermissionError: case NSFileWriteNoPermissionError: return EACCES;
        case NSFileWriteFileExistsError: return EEXIST;
        case NSFileWriteOutOfSpaceError: return ENOSPC;
        case NSFileWriteVolumeReadOnlyError: return EROFS;
        case NSFeatureUnsupportedError: return NOT_SUPPORTED;
        default: return EIO;
    }
}

// The view that Blood draws in. It receives the events of the pointer and the keys.
static NSView *drawing_view(NSWindow *window) {
    for (NSView *view in window.contentView.subviews)
        if ([NSStringFromClass(view.class) isEqualToString:@"UiMetalView"]) return view;
    return nil;
}

NSWindow *main_window(void) {
    for (NSWindow *window in NSApp.windows)
        if (!(window.styleMask & NSWindowStyleMaskNonactivatingPanel) && drawing_view(window)) return window;
    return nil;
}

NSView *main_view(void) { return drawing_view(main_window()); }

uint32_t vein_start(uint64_t host) {
    wake_start(host);
    if (!host) return 1;
    watch_start();
    inbox_start();
    drop_target_start();
    title_bar_start();
    system_colors_start();
    return 0;
}

void vein_stop(void) {
    system_colors_stop();
    title_bar_stop();
    open_stop();
    connect_stop();
    watch_stop();
    inbox_stop();
    wake_start(0);
}
