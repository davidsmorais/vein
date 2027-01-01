// Passwords of network drives in the Keychain of the user. The program keeps them only there.
#import "network.h"
#import <Security/Security.h>

static NSMutableDictionary *entry_of(NSURL *address) {
    return [@{
        (__bridge id)kSecClass : (__bridge id)kSecClassGenericPassword,
        (__bridge id)kSecAttrService : [@"VeinExplorer:" stringByAppendingString:address.absoluteString],
    } mutableCopy];
}

NSString *keychain_find(NSURL *address) {
    NSMutableDictionary *query = entry_of(address);
    query[(__bridge id)kSecReturnData] = @YES;
    CFTypeRef found = NULL;
    if (SecItemCopyMatching((__bridge CFDictionaryRef)query, &found) != errSecSuccess) return nil;
    return [[NSString alloc] initWithData:(__bridge_transfer NSData *)found encoding:NSUTF8StringEncoding];
}

void keychain_keep(NSURL *address, NSString *password) {
    keychain_forget(address);
    NSMutableDictionary *entry = entry_of(address);
    entry[(__bridge id)kSecAttrAccount] = address.user ?: @"";
    entry[(__bridge id)kSecAttrLabel] = [NSString stringWithFormat:@"VeinExplorer (%@)", address.host];
    entry[(__bridge id)kSecValueData] = [password dataUsingEncoding:NSUTF8StringEncoding];
    SecItemAdd((__bridge CFDictionaryRef)entry, NULL);
}

void keychain_forget(NSURL *address) { SecItemDelete((__bridge CFDictionaryRef)entry_of(address)); }
