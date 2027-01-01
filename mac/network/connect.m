// Connecting folders of other computers, and letting them go. macOS mounts them itself; when no
// password was typed it asks for one in its own way.
#import "network.h"
#include <NetFS/NetFS.h>
#include <errno.h>

// In step with `net_connect` in src/workers/network_lane.blood.
enum { NET_READY, NET_STOPPED, NET_STRANGER, NET_REFUSED };

// Beside the bits of the kinds: this computer can keep passwords.
#define NET_KEEPS_PASSWORDS 256u

// How macOS names each kind. SSH would need a program that macOS does not bring.
static NSString *const SCHEMES[NET_KINDS] = {@"smb", nil, @"https", @"ftp"};

// One bit for each kind that works here.
uint32_t vein_net_kinds(void) { return 1u << NET_SHARE | 1u << NET_DAV | 1u << NET_FTP | NET_KEEPS_PASSWORDS; }

static uint64_t net_answer(uint32_t outcome, uint32_t code, NSString *text) {
    Blob *b = blob_new();
    if (!b) return 0;
    blob_put(b, &outcome, 4);
    blob_put(b, &code, 4);
    blob_puts(b, text.UTF8String);
    return handle_of(b);
}

// The address in a request, or nil for a kind that does not work here.
static NSURL *address_of(uint32_t kind, NSArray<NSString *> *given) {
    if (kind >= NET_KINDS || !SCHEMES[kind] || given.count < FIELDS) return nil;
    NSURLComponents *address = [NSURLComponents new];
    address.scheme = SCHEMES[kind];
    address.host = given[HOST];
    if (given[PORT].length) address.port = @(given[PORT].integerValue);
    if (given[USER].length) address.user = given[USER];
    address.path = [@"/" stringByAppendingString:given[FOLDER]];
    return address.URL;
}

// The connection a worker waits for. macOS may be asking for a password or showing why it failed, and
// that lasts until someone answers, so the end of the program has to be able to give it up.
static dispatch_semaphore_t g_waiting;
static AsyncRequestID g_request;

static int mount_address(NSURL *address, NSString *password, NSArray<NSString *> **folders) {
    dispatch_semaphore_t done = dispatch_semaphore_create(0);
    __block int outcome = ECANCELED;
    __block NSArray<NSString *> *mounted = nil;
    AsyncRequestID request = NULL;
    dispatch_queue_t queue = dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0);
    // With a password in hand the dialog of the window says what went wrong, and macOS stays quiet.
    NSMutableDictionary *how = password ? [@{(__bridge NSString *)kNAUIOptionKey : (__bridge NSString *)kNAUIOptionNoUI} mutableCopy] : nil;
    int refused = NetFSMountURLAsync((__bridge CFURLRef)address, NULL, (__bridge CFStringRef)(password ? address.user : nil), (__bridge CFStringRef)password, (__bridge CFMutableDictionaryRef)how, NULL, &request, queue, ^(int status, AsyncRequestID id, CFArrayRef points) {
        (void)id;
        mounted = [(__bridge NSArray *)points copy];
        outcome = status;
        dispatch_semaphore_signal(done);
    });
    if (refused) return refused;
    dispatch_async(dispatch_get_main_queue(), ^{ g_request = request; g_waiting = done; });
    dispatch_semaphore_wait(done, DISPATCH_TIME_FOREVER);
    dispatch_async(dispatch_get_main_queue(), ^{ if (g_waiting == done) g_waiting = nil; });
    *folders = mounted;
    return outcome;
}

void connect_stop(void) {
    if (!g_waiting) return;
    NetFSMountURLCancel(g_request);
    dispatch_semaphore_signal(g_waiting);
}

// See vein_net_connect in win/network/connect.c for what it answers.
uint64_t vein_net_connect(uint32_t kind, const uint8_t *request, size_t n) {
    @autoreleasepool {
        NSArray<NSString *> *given = texts_of(request, n);
        NSURL *address = address_of(kind, given);
        if (!address) return net_answer(NET_REFUSED, EINVAL, @"");
        bool typed = given[PASSWORD].length > 0;
        NSString *password = typed ? given[PASSWORD] : keychain_find(address);
        NSArray<NSString *> *folders = nil;
        int error = mount_address(address, password, &folders);
        if (error == ECANCELED || error == userCanceledErr) return net_answer(NET_STOPPED, 0, @"");
        // A folder that was already connected is as good as a new one.
        if (!folders.count || (error && error != EEXIST)) return net_answer(NET_REFUSED, error > 0 ? error_code(error) : EIO, @"");
        // Only a password that worked is worth keeping.
        if (typed && given[REMEMBER].length) keychain_keep(address, password);
        return net_answer(NET_READY, 0, folders.firstObject);
    }
}

void vein_net_forget(uint32_t kind, const uint8_t *request, size_t n) {
    @autoreleasepool {
        NSURL *address = address_of(kind, texts_of(request, n));
        if (address) keychain_forget(address);
    }
}

uint32_t vein_net_disconnect(const uint8_t *path, size_t n) {
    @autoreleasepool {
        dispatch_semaphore_t done = dispatch_semaphore_create(0);
        __block uint32_t code = 0;
        [NSFileManager.defaultManager unmountVolumeAtURL:[NSURL fileURLWithPath:text_of(path, n)] options:NSFileManagerUnmountWithoutUI completionHandler:^(NSError *error) {
            if (error) code = code_of(error);
            dispatch_semaphore_signal(done);
        }];
        dispatch_semaphore_wait(done, DISPATCH_TIME_FOREVER);
        return code;
    }
}
