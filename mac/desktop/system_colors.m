// The colors that macOS uses for its own programs, for the theme that follows them.
#import "../core/vein_mac.h"

static id g_look_watcher, g_accent_watcher;

static uint32_t channel(CGFloat part) { return (uint32_t)lround(fmin(fmax(part, 0), 1) * 255); }

// `color` as 0xRRGGBB. Many system colors are partly transparent, so this function draws them on top of `back`.
static uint32_t laid_over(NSColor *color, NSColor *back) {
    NSColor *top = [color colorUsingColorSpace:NSColorSpace.sRGBColorSpace], *under = [back colorUsingColorSpace:NSColorSpace.sRGBColorSpace];
    if (!top || !under) return 0;
    CGFloat a = top.alphaComponent, b = 1 - a;
    return channel(top.redComponent * a + under.redComponent * b) << 16 | channel(top.greenComponent * a + under.greenComponent * b) << 8 | channel(top.blueComponent * a + under.blueComponent * b);
}

// Fills `out` in the order of `system_palette` in src/theme/system.blood. 0 when there are no colors.
uint32_t vein_system_colors(uint32_t *out, size_t n) {
    @autoreleasepool {
        [NSApplication.sharedApplication.effectiveAppearance performAsCurrentDrawingAppearance:^{
            NSColor *page = NSColor.controlBackgroundColor, *window = NSColor.windowBackgroundColor;
            NSArray<NSColor *> *stripes = NSColor.alternatingContentBackgroundColors;
            uint32_t colors[] = {
                laid_over(page, page),
                laid_over(window, window),
                laid_over(NSColor.separatorColor, window),
                laid_over(NSColor.labelColor, page),
                laid_over(NSColor.secondaryLabelColor, page),
                laid_over(NSColor.unemphasizedSelectedContentBackgroundColor, window),
                laid_over(NSColor.quaternaryLabelColor, window),
                laid_over(NSColor.selectedContentBackgroundColor, page),
                laid_over(stripes.lastObject ?: page, page),
            };
            for (size_t i = 0; i < n && i < sizeof colors / sizeof *colors; i++) out[i] = colors[i];
        }];
        return 1;
    }
}

// The window reads the colors each time it wakes.
void system_colors_start(void) {
    void (^changed)(NSNotification *) = ^(NSNotification *note) { (void)note; vein_wake(); };
    g_look_watcher = [NSDistributedNotificationCenter.defaultCenter addObserverForName:@"AppleInterfaceThemeChangedNotification" object:nil queue:NSOperationQueue.mainQueue usingBlock:changed];
    g_accent_watcher = [NSNotificationCenter.defaultCenter addObserverForName:NSSystemColorsDidChangeNotification object:nil queue:NSOperationQueue.mainQueue usingBlock:changed];
}

void system_colors_stop(void) {
    if (g_look_watcher) [NSDistributedNotificationCenter.defaultCenter removeObserver:g_look_watcher];
    if (g_accent_watcher) [NSNotificationCenter.defaultCenter removeObserver:g_accent_watcher];
    g_look_watcher = g_accent_watcher = nil;
}
