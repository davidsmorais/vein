// The color, the opacity and the monitor of the window.
#import "../core/vein_mac.h"

#define BLOOD_RED 0xd4213du

static uint32_t channel(CGFloat part) { return (uint32_t)lround(fmin(fmax(part, 0), 1) * 255); }

// The accent color of macOS as 0xRRGGBB.
uint32_t vein_accent(void) {
    @autoreleasepool {
        NSColor *c = [NSColor.controlAccentColor colorUsingColorSpace:NSColorSpace.sRGBColorSpace];
        return c ? channel(c.redComponent) << 16 | channel(c.greenComponent) << 8 | channel(c.blueComponent) : BLOOD_RED;
    }
}

// The size in pixels of the monitor that shows most of the window. The width is in the low 32 bits, and the height is in the high 32 bits.
uint64_t vein_monitor(void) {
    NSScreen *screen = main_window().screen;
    if (!screen) return 0;
    uint64_t w = (uint64_t)(screen.frame.size.width * screen.backingScaleFactor), h = (uint64_t)(screen.frame.size.height * screen.backingScaleFactor);
    return h << 32 | w;
}

void vein_opacity(uint32_t percent) { main_window().alphaValue = percent / 100.0; }

// The title bar is the toolbar, and the window itself draws it.
void vein_caption(uint32_t light, uint32_t back, uint32_t text, uint32_t see) { (void)light; (void)back; (void)text; (void)see; }
