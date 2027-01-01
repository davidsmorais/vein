// The folders that every user has, and the drives.
#import "../core/vein_mac.h"

// name NUL path NUL, for each folder that exists.
uint64_t vein_places(void) {
    @autoreleasepool {
        static const struct { const char *name; NSSearchPathDirectory folder; } FOLDERS[] = {
            {"Desktop", NSDesktopDirectory}, {"Downloads", NSDownloadsDirectory}, {"Documents", NSDocumentDirectory},
            {"Pictures", NSPicturesDirectory}, {"Music", NSMusicDirectory}, {"Videos", NSMoviesDirectory},
        };
        Blob *b = blob_new();
        if (!b) return 0;
        blob_puts(b, "Home");
        blob_puts(b, NSHomeDirectory().fileSystemRepresentation);
        for (size_t i = 0; i < sizeof FOLDERS / sizeof FOLDERS[0]; i++) {
            NSString *path = NSSearchPathForDirectoriesInDomains(FOLDERS[i].folder, NSUserDomainMask, YES).firstObject;
            if (!path || !path_exists(path.fileSystemRepresentation)) continue;
            blob_puts(b, FOLDERS[i].name);
            blob_puts(b, path.fileSystemRepresentation);
        }
        return handle_of(b);
    }
}

static bool says(NSDictionary *facts, NSURLResourceKey key) { return [facts[key] boolValue]; }

static uint64_t drive_kind(NSDictionary *facts) {
    if (!says(facts, NSURLVolumeIsLocalKey)) return DRIVE_NETWORK | DRIVE_CONNECTED | DRIVE_NO_BIN;
    uint64_t kind = says(facts, NSURLVolumeIsInternalKey) ? DRIVE_INTERNAL : DRIVE_EXTERNAL;
    return says(facts, NSURLVolumeIsReadOnlyKey) && ![facts[NSURLVolumeURLKey] isEqual:[NSURL fileURLWithPath:@"/"]] ? kind | DRIVE_NO_BIN : kind;
}

// Records: u64 total, u64 free, u64 kind, path NUL, label NUL.
uint64_t vein_drives(void) {
    @autoreleasepool {
        NSArray *keys = @[NSURLVolumeLocalizedNameKey, NSURLVolumeTotalCapacityKey, NSURLVolumeAvailableCapacityKey, NSURLVolumeAvailableCapacityForImportantUsageKey,
                          NSURLVolumeIsLocalKey, NSURLVolumeIsInternalKey, NSURLVolumeIsReadOnlyKey, NSURLVolumeURLKey];
        NSArray<NSURL *> *drives = [NSFileManager.defaultManager mountedVolumeURLsIncludingResourceValuesForKeys:keys options:NSVolumeEnumerationSkipHiddenVolumes];
        Blob *b = blob_new();
        for (NSURL *drive in b ? drives : @[]) {
            NSDictionary *facts = [drive resourceValuesForKeys:keys error:NULL];
            if (!facts) continue;
            uint64_t total = [facts[NSURLVolumeTotalCapacityKey] unsignedLongLongValue], kind = drive_kind(facts);
            // The space that macOS can clear automatically counts as free, as in Finder. Only a few drives give this value.
            uint64_t left = [facts[NSURLVolumeAvailableCapacityForImportantUsageKey] unsignedLongLongValue];
            if (!left) left = [facts[NSURLVolumeAvailableCapacityKey] unsignedLongLongValue];
            blob_put(b, &total, 8);
            blob_put(b, &left, 8);
            blob_put(b, &kind, 8);
            blob_put_path(b, drive);
            blob_puts(b, [facts[NSURLVolumeLocalizedNameKey] UTF8String] ?: drive.lastPathComponent.UTF8String);
        }
        return handle_of(b);
    }
}
