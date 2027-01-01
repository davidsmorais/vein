// The menus at the top of the screen. The toolkit makes the menus that every program has, and this file
// adds the others.
// When the user selects an entry, the entry types its keys in the window. Thus the menus and the keyboard
// always do the same.
// The entries show their keys but never react to them, because only the window knows when the keys have a
// different meaning.
// An example is Command and Delete in a text box.
#import "../core/vein_mac.h"

#define OURS 9001 // the tag of the entries that this file adds
#define WORDS_EACH 3

@interface VeinMenu : NSMenu
@end

@interface VeinMenuTyper : NSObject
- (void)type:(NSMenuItem *)item;
@end

// The positions of the keys on the keyboard. The window uses the character, but macOS must have the two values.
static unsigned short key_code(unichar key) {
    static const char letters[] = "asdfhgzxcv\0bqweryt123465=97-80]ou[ip\0lj'k;\\,/nm.";
    const char *at = key < 128 ? memchr(letters, (int)key, sizeof letters - 1) : NULL;
    if (at) return (unsigned short)(at - letters);
    switch (key) {
        case NSUpArrowFunctionKey: return 126;
        case NSBackspaceCharacter: return 51;
        default: return 0;
    }
}

static BOOL has_keys_of(NSMenuItem *item, NSEvent *press) {
    const NSEventModifierFlags held = NSEventModifierFlagCommand | NSEventModifierFlagShift | NSEventModifierFlagOption | NSEventModifierFlagControl;
    if (!item.keyEquivalent.length || (press.modifierFlags & held) != item.keyEquivalentModifierMask) return NO;
    return [[press charactersByApplyingModifiers:NSEventModifierFlagCommand] isEqualToString:item.keyEquivalent];
}

// Reacts to the keys of the toolkit entries, and to none of the entries from this file. A delegate that
// refuses
// is not sufficient, because macOS asks the delegate and then examines the entries in all cases.
@implementation VeinMenu
- (BOOL)performKeyEquivalent:(NSEvent *)press {
    for (NSMenuItem *item in self.itemArray) {
        if (item.tag == OURS || !has_keys_of(item, press)) continue;
        [self performActionForItemAtIndex:[self indexOfItem:item]];
        return YES;
    }
    return NO;
}
@end

@implementation VeinMenuTyper
- (void)type:(NSMenuItem *)item {
    NSWindow *window = main_window();
    if (!window || window.attachedSheet) return;
    NSString *key = item.keyEquivalent;
    NSEvent *press = [NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint modifierFlags:item.keyEquivalentModifierMask timestamp:NSProcessInfo.processInfo.systemUptime windowNumber:window.windowNumber context:nil characters:key charactersIgnoringModifiers:key isARepeat:NO keyCode:key_code([key characterAtIndex:0])];
    [NSApp postEvent:press atStart:NO];
}
@end

static VeinMenuTyper *g_typer;

// `keys` in the format of src/state/mac_keys.blood: "Shift+Ctrl+N", where Ctrl is the Command key.
static void set_keys(NSMenuItem *item, NSString *keys) {
    NSArray<NSString *> *parts = [keys componentsSeparatedByString:@"+"];
    NSEventModifierFlags held = 0;
    if ([parts containsObject:@"Ctrl"]) held |= NSEventModifierFlagCommand;
    if ([parts containsObject:@"Shift"]) held |= NSEventModifierFlagShift;
    if ([parts containsObject:@"Alt"]) held |= NSEventModifierFlagOption;
    unichar up = NSUpArrowFunctionKey, back = NSBackspaceCharacter;
    NSString *key = parts.lastObject.lowercaseString;
    if ([key isEqualToString:@"↑"]) key = [NSString stringWithCharacters:&up length:1];
    if ([key isEqualToString:@"⌫"]) key = [NSString stringWithCharacters:&back length:1];
    item.keyEquivalent = key;
    item.keyEquivalentModifierMask = held;
}

static NSMenuItem *entry(NSString *title, NSString *keys) {
    NSMenuItem *item = title.length ? [[NSMenuItem alloc] initWithTitle:title action:@selector(type:) keyEquivalent:@""] : [NSMenuItem separatorItem];
    item.tag = OURS;
    if (!title.length) return item;
    item.target = g_typer;
    set_keys(item, keys);
    return item;
}

static void remove_ours(NSMenu *bar) {
    for (NSMenuItem *top in bar.itemArray.copy) {
        if (top.tag == OURS) { [bar removeItem:top]; continue; }
        for (NSMenuItem *item in top.submenu.itemArray.copy) if (item.tag == OURS) [top.submenu removeItem:item];
    }
}

// Replaces a menu of the toolkit with a menu from this file that has the same entries.
static NSMenu *make_ours(NSMenuItem *top) {
    NSMenu *theirs = top.submenu;
    if ([theirs isKindOfClass:VeinMenu.class]) return theirs;
    NSMenu *ours = [[VeinMenu alloc] initWithTitle:theirs.title];
    for (NSMenuItem *item in theirs.itemArray.copy) {
        [theirs removeItem:item];
        [ours addItem:item];
    }
    top.submenu = ours;
    return ours;
}

// The menu of the bar that contains an entry with the action `action`.
static NSMenu *menu_with(NSMenu *bar, SEL action) {
    for (NSMenuItem *top in bar.itemArray)
        for (NSMenuItem *item in top.submenu.itemArray) if (item.action == action) return make_ours(top);
    return nil;
}

static NSMenu *new_menu(NSMenu *bar, NSString *title, NSInteger at) {
    NSMenuItem *top = [[NSMenuItem alloc] initWithTitle:title action:NULL keyEquivalent:@""];
    top.tag = OURS;
    top.submenu = [[VeinMenu alloc] initWithTitle:title];
    [bar insertItem:top atIndex:MIN(at, bar.numberOfItems)];
    return top.submenu;
}

// Gives the toolkit entries their text in the language of the window.
static void rename_entry(NSMenu *bar, NSString *action, NSString *title) {
    for (NSMenuItem *top in bar.itemArray)
        for (NSMenuItem *item in top.submenu.itemArray)
            if (item.tag != OURS && [NSStringFromSelector(item.action) isEqualToString:action]) item.title = title;
}

// `words` is a list of groups of three, in the format of src/app/menu_bar.blood:
//   a menu:           its title, "menu", and its position in the bar or an action that the toolkit menu
//   contains
//   an entry:         its title, its keys, "" (an entry without a title is a line)
//   a name to change: the title, "name", and the action of the entry
void vein_menu_bar(const uint8_t *words, size_t n) {
    @autoreleasepool {
        NSMenu *bar = NSApp.mainMenu, *menu = nil;
        if (!bar) return;
        if (!g_typer) g_typer = [VeinMenuTyper new];
        remove_ours(bar);
        NSArray<NSString *> *all = texts_of(words, n);
        NSInteger at = 0;
        for (NSUInteger i = 0; i + WORDS_EACH <= all.count; i += WORDS_EACH) {
            NSString *title = all[i], *keys = all[i + 1], *what = all[i + 2];
            if ([keys isEqualToString:@"name"]) { rename_entry(bar, what, title); continue; }
            if (![keys isEqualToString:@"menu"]) { [menu insertItem:entry(title, keys) atIndex:at++]; continue; }
            menu = [what hasSuffix:@":"] ? menu_with(bar, NSSelectorFromString(what)) : new_menu(bar, title, what.integerValue);
            if (title.length) menu.title = title;
            at = 0;
        }
    }
}
