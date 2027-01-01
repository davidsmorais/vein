// The declarations that the files for network drives share.
#pragma once
#include "../core/vein_win.h"

#define NET_TEXT 2048

// Must be the same as `NetKind` in src/network/address.blood.
enum { NET_SHARE, NET_SSH, NET_DAV, NET_FTP };

// An added bit, next to the bits of the types: this computer can keep passwords.
#define NET_KEEPS_PASSWORDS 256u

typedef struct NetAsk {
    int kind;
    unsigned port; // 0 for the default port
    wchar_t host[256], user[128], path[1024];
    wchar_t trusted[NET_TEXT];          // the fingerprints that the user agreed to
    wchar_t letter;                     // the drive to use, or 0 for a shared folder without a drive
    wchar_t password[512];              // the typed password, or that of the key file. Empty to use the one that Windows keeps
    wchar_t key_file[MAX_PATH];
    bool remember;
} NetAsk;

// Must be the same as `net_connect` in src/workers/network_lane.blood.
enum { NET_READY, NET_STOPPED, NET_STRANGER, NET_REFUSED };

typedef struct NetAnswer {
    uint32_t outcome;
    uint32_t code;          // the reason why Windows refused, or 0
    wchar_t text[NET_TEXT]; // the drive, the fingerprints of an unknown server, or the error text
} NetAnswer;

// connect.c
bool letter_free(wchar_t letter);

// child.c
bool child_run(wchar_t *command, const char *input, char *out, size_t cap, DWORD *code);
HANDLE child_start(wchar_t *command, wchar_t *environment, DWORD *pid);

// host_key.c
bool key_tools_here(void);
bool host_trusted(const NetAsk *ask, wchar_t *algorithms, size_t cap, NetAnswer *answer);

// credentials.c
void credential_find(const NetAsk *ask, wchar_t *password, size_t cap);
uint32_t credential_keep(const NetAsk *ask, const wchar_t *password);
void credential_forget(const NetAsk *ask);

// share.c
bool shares_here(void);
void share_connect(const NetAsk *ask, NetAnswer *answer);
uint32_t share_end(const wchar_t *name);

// mount.c
bool mounts_here(void);
void mount_connect(const NetAsk *ask, NetAnswer *answer);
uint32_t mount_end(wchar_t letter);
