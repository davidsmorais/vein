// Opens files with other programs, and lets the user select a picture.
#import "../core/vein_mac.h"
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#include <errno.h>

#define NO_PROGRAM 1155u // the same value as in src/native/errors.blood

static NSURL *url_of(NSString *text) { return [text containsString:@"://"] ? [NSURL URLWithString:text] : [NSURL fileURLWithPath:text]; }

static uint32_t open_it(NSString *text) {
    NSURL *url = url_of(text);
    if (!url) return EINVAL;
    if (url.isFileURL && !path_exists(url.fileSystemRepresentation)) return ENOENT;
    return [NSWorkspace.sharedWorkspace openURL:url] ? 0 : NO_PROGRAM;
}

static void open_with(NSURL *file) {
    NSOpenPanel *panel = [NSOpenPanel openPanel];
    panel.directoryURL = [NSURL fileURLWithPath:@"/Applications"];
    panel.allowedContentTypes = @[UTTypeApplicationBundle];
    [panel beginSheetModalForWindow:main_window() completionHandler:^(NSModalResponse answer) {
        if (answer != NSModalResponseOK || !panel.URL) return;
        [NSWorkspace.sharedWorkspace openURLs:@[file] withApplicationAtURL:panel.URL configuration:[NSWorkspaceOpenConfiguration configuration] completionHandler:nil];
    }];
}

// The Get Info window of Finder. Finder offers it to all programs as a service.
static uint32_t show_info(NSURL *file) {
    NSPasteboard *board = [NSPasteboard pasteboardWithUniqueName];
    NSPasteboardType names = @"NSFilenamesPboardType";
    [board declareTypes:@[names] owner:nil];
    [board setPropertyList:@[file.path] forType:names];
    bool shown = NSPerformService(@"Finder/Show Info", board);
    [board releaseGlobally];
    return shown ? 0 : NOT_SUPPORTED;
}

// verb: 0 open, which workers use. 1 open with and 2 properties, which the thread of the window uses.
uint32_t vein_open(const uint8_t *path, size_t n, uint32_t verb) {
    @autoreleasepool {
        NSString *text = text_of(path, n);
        if (verb == 0) return open_it(text);
        if (verb == 2) return show_info([NSURL fileURLWithPath:text]);
        open_with([NSURL fileURLWithPath:text]);
        return 0;
    }
}

uint32_t vein_terminal(const uint8_t *dir, size_t n) {
    @autoreleasepool {
        NSWorkspace *space = NSWorkspace.sharedWorkspace;
        NSURL *terminal = [space URLForApplicationWithBundleIdentifier:@"com.apple.Terminal"];
        if (!terminal) return ENOENT;
        [space openURLs:@[[NSURL fileURLWithPath:text_of(dir, n)]] withApplicationAtURL:terminal configuration:[NSWorkspaceOpenConfiguration configuration] completionHandler:nil];
        return 0;
    }
}

// Finder opens a folder. For any other item, Finder opens the folder that contains it and selects the item.
uint32_t vein_explorer(const uint8_t *path, size_t n) {
    @autoreleasepool {
        NSURL *file = [NSURL fileURLWithPath:text_of(path, n)];
        NSNumber *folder = nil;
        if (![file getResourceValue:&folder forKey:NSURLIsDirectoryKey error:NULL]) return ENOENT;
        if (folder.boolValue) return [NSWorkspace.sharedWorkspace selectFile:nil inFileViewerRootedAtPath:file.path] ? 0 : ENOENT;
        [NSWorkspace.sharedWorkspace activateFileViewerSelectingURLs:@[file]];
        return 0;
    }
}

// The worker that waits for a picture. With it, the end of the program does not wait for the picture too.
static dispatch_semaphore_t g_waiting;

// Asks the user for one picture. The first of `words` is the title. A worker calls this function.
// Returns a blob
// with the path of the picture, or 0 when the user cancels.
uint64_t vein_pick_image(const uint8_t *words, size_t n) {
    NSString *title = texts_of(words, n).firstObject ?: @"";
    dispatch_semaphore_t done = dispatch_semaphore_create(0);
    __block NSURL *chosen = nil;
    dispatch_async(dispatch_get_main_queue(), ^{
        g_waiting = done;
        NSOpenPanel *panel = [NSOpenPanel openPanel];
        panel.message = title;
        panel.allowedContentTypes = @[UTTypeImage];
        [panel beginSheetModalForWindow:main_window() completionHandler:^(NSModalResponse answer) {
            if (answer == NSModalResponseOK) chosen = panel.URL;
            g_waiting = nil;
            dispatch_semaphore_signal(done);
        }];
    });
    dispatch_semaphore_wait(done, DISPATCH_TIME_FOREVER);
    if (!chosen) return 0;
    Blob *b = blob_new();
    if (b) blob_put_path(b, chosen);
    return handle_of(b);
}

void open_stop(void) { if (g_waiting) dispatch_semaphore_signal(g_waiting); }
