// What the user set up in Finder: the folders in its sidebar, the tagged files and the settings that this
// program also has. This code only reads. It changes nothing in macOS.
#import "../core/vein_mac.h"
#import <CoreServices/CoreServices.h>

static void put_pair(Blob *b, NSString *kind, NSString *value) {
    blob_puts(b, kind.UTF8String);
    blob_puts(b, value.UTF8String);
}

// Finder keeps some switches as a number and some as a text, such as "YES".
static bool finder_switch(NSString *key, bool usual) {
    id value = CFBridgingRelease(CFPreferencesCopyAppValue((__bridge CFStringRef)key, CFSTR("com.apple.finder")));
    return [value respondsToSelector:@selector(boolValue)] ? [value boolValue] : usual;
}

static void put_options(Blob *b) {
    put_pair(b, @"option", finder_switch(@"AppleShowAllFiles", false) ? @"hidden-files=on" : @"hidden-files=off");
    put_pair(b, @"option", finder_switch(@"FXEnableExtensionChangeWarning", true) ? @"warn-extension=on" : @"warn-extension=off");
    NSDictionary *views = @{@"Nlsv": @"view=Details", @"icnv": @"view=Icons", @"clmv": @"view=Columns", @"glyv": @"view=Large icons"};
    id view = CFBridgingRelease(CFPreferencesCopyAppValue(CFSTR("FXPreferredViewStyle"), CFSTR("com.apple.finder")));
    if ([view isKindOfClass:NSString.class] && views[view]) put_pair(b, @"option", views[view]);
}

// Apple gives no other function that reads this list. The old one still operates and asks for no permission.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
static void put_sidebar_folders(Blob *b) {
    id list = CFBridgingRelease(LSSharedFileListCreate(NULL, kLSSharedFileListFavoriteItems, NULL));
    if (!list) return;
    NSArray *items = CFBridgingRelease(LSSharedFileListCopySnapshot((__bridge LSSharedFileListRef)list, NULL));
    for (id item in items) {
        NSURL *url = CFBridgingRelease(LSSharedFileListItemCopyResolvedURL((__bridge LSSharedFileListItemRef)item, kLSSharedFileListNoUserInteraction | kLSSharedFileListDoNotMountVolumes, NULL));
        if (!url.isFileURL || !url.hasDirectoryPath) continue;
        blob_puts(b, "folder");
        blob_put_path(b, url);
    }
}
#pragma clang diagnostic pop

// Spotlight gives each tag as its name, a new line and the number of its color. 0 is a tag without a color.
static NSString *color_of_tag(NSString *tag) {
    static NSString *const COLORS[] = {nil, @"gray", @"green", @"purple", @"blue", @"yellow", @"red", @"orange"};
    NSRange line = [tag rangeOfString:@"\n" options:NSBackwardsSearch];
    if (line.location == NSNotFound) return nil;
    NSInteger color = [tag substringFromIndex:NSMaxRange(line)].integerValue;
    return color > 0 && color < 8 ? COLORS[color] : nil;
}

static void put_tags_of(Blob *b, MDItemRef file) {
    NSString *path = CFBridgingRelease(MDItemCopyAttribute(file, kMDItemPath));
    NSArray *tags = CFBridgingRelease(MDItemCopyAttribute(file, CFSTR("_kMDItemUserTags")));
    if (!path) return;
    bool colored = false;
    for (NSString *tag in tags) {
        NSString *color = color_of_tag(tag);
        if (!color) continue;
        colored = true;
        put_pair(b, @"tag", [NSString stringWithFormat:@"tag:%@|%@", color, path]);
    }
    if (!colored) put_pair(b, @"colorless", path);
}

// Spotlight knows all the tagged files. Thus, it is not necessary to look in each folder.
static void put_tagged_files(Blob *b) {
    id query = CFBridgingRelease(MDQueryCreate(NULL, CFSTR("kMDItemUserTags == '*'"), NULL, NULL));
    MDQueryRef search = (__bridge MDQueryRef)query;
    if (!search || !MDQueryExecute(search, kMDQuerySynchronous)) return;
    for (CFIndex i = 0; i < MDQueryGetResultCount(search); i++) put_tags_of(b, (MDItemRef)MDQueryGetResultAtIndex(search, i));
}

// Pairs of a kind NUL and a value NUL. See `read_setup` in src/system_import/setup.blood.
uint64_t vein_system_setup(void) {
    @autoreleasepool {
        Blob *b = blob_new();
        if (!b) return 0;
        put_sidebar_folders(b);
        put_tagged_files(b);
        put_options(b);
        return handle_of(b);
    }
}
