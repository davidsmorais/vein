// The icon that macOS shows for a file: the icon of its type, or its own icon.
#import "../core/vein_mac.h"
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

#define RGBA 4

// The item that the icon is for. It must agree with `IconOf` in src/theme/programs/state.blood.
#define OF_ITSELF 1u
#define OF_ANY_FOLDER 2u

// No icon for a type that no program declared to macOS.
static NSImage *icon_of(NSString *path, uint32_t of) {
    if (of == OF_ANY_FOLDER) return [NSWorkspace.sharedWorkspace iconForContentType:UTTypeFolder];
    if (of == OF_ITSELF && path_exists(path.fileSystemRepresentation)) return [NSWorkspace.sharedWorkspace iconForFile:path];
    UTType *type = path.pathExtension.length ? [UTType typeWithFilenameExtension:path.pathExtension] : nil;
    return type && !type.isDynamic ? [NSWorkspace.sharedWorkspace iconForContentType:type] : nil;
}

// macOS draws with colors that are already multiplied by their alpha. The window must have the initial colors.
static void put_plain(Blob *b, const uint8_t *pixels, size_t count) {
    for (const uint8_t *p = pixels; p < pixels + count * RGBA; p += RGBA) {
        uint8_t a = p[3], out[RGBA] = {0, 0, 0, a};
        for (int i = 0; a && i < 3; i++) out[i] = (uint8_t)MIN(255, (p[i] * 255 + a / 2) / a);
        blob_put(b, out, RGBA);
    }
}

// u32 side, then that number of rows of RGBA pixels. 0 when there is no useful icon.
uint64_t vein_file_icon(const uint8_t *path, size_t n, uint32_t px, uint32_t of) {
    @autoreleasepool {
        NSImage *icon = icon_of(text_of(path, n), of);
        if (!icon || !px) return 0;
        NSMutableData *pixels = [NSMutableData dataWithLength:(NSUInteger)px * px * RGBA];
        CGColorSpaceRef colors = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
        CGContextRef canvas = CGBitmapContextCreate(pixels.mutableBytes, px, px, 8, (size_t)px * RGBA, colors, (uint32_t)kCGImageAlphaPremultipliedLast | (uint32_t)kCGBitmapByteOrder32Big);
        CGColorSpaceRelease(colors);
        if (!canvas) return 0;
        NSGraphicsContext *before = NSGraphicsContext.currentContext;
        NSGraphicsContext.currentContext = [NSGraphicsContext graphicsContextWithCGContext:canvas flipped:NO];
        [icon drawInRect:NSMakeRect(0, 0, px, px) fromRect:NSZeroRect operation:NSCompositingOperationCopy fraction:1];
        NSGraphicsContext.currentContext = before;
        CGContextRelease(canvas);
        Blob *b = blob_new();
        if (!b) return 0;
        blob_put(b, &px, 4);
        put_plain(b, pixels.bytes, (size_t)px * px);
        return handle_of(b);
    }
}
