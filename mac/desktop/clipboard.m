// Files on the clipboard.
#import "../core/vein_mac.h"

// macOS has no cut operation for files. This type marks a cut from Vein, and other programs see a copy.
static NSPasteboardType const CUT = @"dev.vein.cut";

uint32_t vein_clip_set(const uint8_t *list, size_t n, uint32_t cut) {
    @autoreleasepool {
        NSPasteboard *board = NSPasteboard.generalPasteboard;
        [board clearContents];
        if (![board writeObjects:urls_of(list, n)]) return 1;
        if (cut) {
            [board addTypes:@[CUT] owner:nil];
            [board setString:@"1" forType:CUT];
        }
        return 0;
    }
}

// u8 cut, then the paths. 0 when the clipboard contains no files.
uint64_t vein_clip_get(void) {
    @autoreleasepool {
        NSPasteboard *board = NSPasteboard.generalPasteboard;
        NSArray<NSURL *> *files = [board readObjectsForClasses:@[NSURL.class] options:@{NSPasteboardURLReadingFileURLsOnlyKey: @YES}];
        Blob *b = files.count ? blob_new() : NULL;
        if (!b) return 0;
        uint8_t cut = [board availableTypeFromArray:@[CUT]] != nil;
        blob_put(b, &cut, 1);
        for (NSURL *file in files) blob_put_path(b, file.filePathURL ?: file);
        return handle_of(b);
    }
}

void vein_clip_clear(void) { [NSPasteboard.generalPasteboard clearContents]; }
