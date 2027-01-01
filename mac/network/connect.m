// Connecting shared folders of other computers, and letting them go. macOS asks for the password
// itself and can keep it in the Keychain.
#import "../core/vein_mac.h"
#include <NetFS/NetFS.h>
#include <errno.h>

// In step with `NetKind` in src/network/address.blood and `net_connect` in src/workers/network_lane.blood.
enum { NET_SHARE };
enum { NET_READY, NET_STOPPED, NET_STRANGER, NET_REFUSED };
enum { HOST, PORT, USER, FOLDER, FIELDS };

// One bit for each kind that works here. SSH and FTP would need a program that macOS does not bring.
uint32_t vein_net_kinds(void) { return 1u << NET_SHARE; }

static uint64_t net_answer(uint32_t outcome, uint32_t code, NSString *text) {
    Blob *b = blob_new();
    if (!b) return 0;
    blob_put(b, &outcome, 4);
    blob_put(b, &code, 4);
    blob_puts(b, text.UTF8String);
    return handle_of(b);
}

static NSURL *share_address(NSArray<NSString *> *given) {
    NSURLComponents *address = [NSURLComponents new];
    address.scheme = @"smb";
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

static int mount_share(NSURL *address, NSArray<NSString *> **folders) {
    dispatch_semaphore_t done = dispatch_semaphore_create(0);
    __block int outcome = ECANCELED;
    __block NSArray<NSString *> *mounted = nil;
    AsyncRequestID request = NULL;
    dispatch_queue_t queue = dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0);
    int refused = NetFSMountURLAsync((__bridge CFURLRef)address, NULL, NULL, NULL, NULL, NULL, &request, queue, ^(int status, AsyncRequestID id, CFArrayRef points) {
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

// Gets the host, port, user and folder, each followed by a NUL. See vein_net_connect in
// win/network/connect.c for what it answers.
uint64_t vein_net_connect(uint32_t kind, const uint8_t *request, size_t n) {
    @autoreleasepool {
        NSArray<NSString *> *given = texts_of(request, n);
        NSURL *address = kind == NET_SHARE && given.count >= FIELDS ? share_address(given) : nil;
        if (!address) return net_answer(NET_REFUSED, EINVAL, @"");
        NSArray<NSString *> *folders = nil;
        int error = mount_share(address, &folders);
        if (error == ECANCELED || error == userCanceledErr) return net_answer(NET_STOPPED, 0, @"");
        // A share that was already connected is as good as a new one.
        if (folders.count && (!error || error == EEXIST)) return net_answer(NET_READY, 0, folders.firstObject);
        return net_answer(NET_REFUSED, error > 0 ? error_code(error) : EIO, @"");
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
