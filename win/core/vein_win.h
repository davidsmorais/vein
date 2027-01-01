// The declarations that the C files behind `native.blood` share.
#pragma once
#include <windows.h>
#include <stdint.h>

typedef struct Blob {
    size_t len, cap;
    uint8_t *data;
} Blob;

// core.c
bool blob_put(Blob *b, const void *src, size_t n);
bool blob_put_wide(Blob *b, const wchar_t *w); // as UTF-8, with its NUL
Blob *blob_new(void);
void blob_drop(Blob *b);
uint32_t blood_err(uint32_t e);
wchar_t *widen(const uint8_t *s, size_t n);
void widen_words(const uint8_t *s, size_t n, wchar_t (*out)[80], size_t count); // texts that each end in a NUL, and "" after the last one
wchar_t *widen_path(const uint8_t *s, size_t n); // widen, for paths of more than 260 characters
void vein_wake(void);

// The options of the jobs. They must agree with native.blood.
#define RULE_FAST_COPY 1u
#define RULE_VERIFY 2u
#define RULE_FAST_BIN 4u
bool work_rule(uint32_t rule); // copy.c

extern HWND g_hwnd;
// This window replaces the Open dialog of a different program.
extern bool g_picking;

// watch.c
#define WATCH_DRIVES 8u // an answer to `vein_watch_take`: a drive connected, disconnected, or answered late
#define WATCH_SHELL 16u // the entries of a Windows menu are ready, see shell_menu.c
void watch_start(void);
void watch_stop(void);
void watch_hit(uint32_t bits);

// single_instance.c
void inbox_start(void);
void inbox_stop(void);

// clipboard.c
struct IDataObject;
struct IDataObject *data_object(const uint8_t *list, size_t n); // the files of a path list
void put_hdrop(Blob *b, HANDLE drop);

// drop_target.c
struct IDropTarget *drop_target(void);

// drives.c
bool drive_is_remote(const wchar_t *path);
bool drive_answers(wchar_t letter); // drives.c
bool drive_awake(const wchar_t *path);   // drives.c
// The data that `vein_drives` gives for each drive. It must agree with `read_drives` in src/workers/errand_lane.blood.
#define DRIVE_INTERNAL 0u
#define DRIVE_EXTERNAL 1u
#define DRIVE_NETWORK 2u
#define DRIVE_CONNECTED 4u // a bit adjacent to the kind: the user can disconnect the drive from this computer
#define DRIVE_NO_BIN 8u    // a different bit: a delete operation on this drive is permanent

// share.c
void share_list(Blob *b); // connected folders without a letter, as records of `vein_drives`

// mount.c
bool mount_name(wchar_t letter, wchar_t *name, size_t cap);
