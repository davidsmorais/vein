// The declarations that the files for network drives share.
#pragma once
#import "../core/vein_mac.h"

// Must agree with `NetKind` in src/network/address.blood.
enum { NET_SHARE, NET_SSH, NET_DAV, NET_FTP, NET_KINDS };

// The data that the window sends. It must agree with `packed` in src/workers/network_lane.blood.
enum { HOST, PORT, USER, FOLDER, TRUSTED, LETTER, PASSWORD, KEY_FILE, REMEMBER, FIELDS };

// keychain.m. The address of a password identifies it, and the address includes the name of the user.
NSString *keychain_find(NSURL *address);
void keychain_keep(NSURL *address, NSString *password);
void keychain_forget(NSURL *address);
