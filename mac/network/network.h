// What the files that connect network drives share.
#pragma once
#import "../core/vein_mac.h"

// In step with `NetKind` in src/network/address.blood.
enum { NET_SHARE, NET_SSH, NET_DAV, NET_FTP, NET_KINDS };

// What the window asks for, in step with `packed` in src/workers/network_lane.blood.
enum { HOST, PORT, USER, FOLDER, TRUSTED, LETTER, PASSWORD, KEY_FILE, REMEMBER, FIELDS };

// keychain.m. A password is found by the address it is for, the user's name included.
NSString *keychain_find(NSURL *address);
void keychain_keep(NSURL *address, NSString *password);
void keychain_forget(NSURL *address);
