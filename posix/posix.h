// What the Linux and macOS helpers share. Both answer the same `vein_*` functions as win/, with the
// same records, so that src/native/native.blood serves every system.
#pragma once
#ifdef __linux__
#define _GNU_SOURCE
#endif
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct Blob { size_t len, cap; uint8_t *data; } Blob;

// core.c
bool blob_put(Blob *b, const void *src, size_t n);
bool blob_puts(Blob *b, const char *s); // with its NUL
Blob *blob_new(void);
void blob_drop(Blob *b);
char *dup_range(const uint8_t *s, size_t n); // a NUL terminated copy of a Blood [u8] argument
const char *env_or(const char *name, const char *fallback);
char *home_dir(void);
char *join2(const char *dir, const char *name);
bool path_exists(const char *path);
uint64_t now_ms(void);
uint32_t error_code(int error); // errno as `error_text` in src/native/errors.blood knows it
void wake_start(uint64_t host); // 0 ends it
void vein_wake(void);
uint32_t vein_cancelled(void);
void add_done(uint64_t bytes);    // progress of a copy, which wakes the window now and then
void add_checked(uint64_t bytes); // the same for reading the copy back
// How jobs are done, in step with native.blood. The other rules are for Windows.
#define RULE_VERIFY 2u
bool work_rule(uint32_t rule);

// verify.c
uint32_t verify_copy(const char *from, const char *to);

// file_ops.c
uint32_t remove_tree(const char *path);

// child.c
int run_capture(char *const argv[], const char *input, Blob **out);
uint32_t launch_in(const char *dir, char *const argv[]);

// single_instance.c
void inbox_start(void);
void inbox_stop(void);

// update_check.c
uint64_t update_reply(char kind, const char *text);

// What is said of each drive, in step with `read_drives` in src/workers/errand_lane.blood.
#define DRIVE_INTERNAL 0u
#define DRIVE_EXTERNAL 1u
#define DRIVE_NETWORK 2u
#define DRIVE_CONNECTED 4u // a bit beside the kind: it can be taken off this computer
#define DRIVE_NO_BIN 8u    // another: what is deleted there can't be brought back

#define ERR_CANCELLED 1223u // these two as in src/native/errors.blood
#define NOT_SUPPORTED 50u
#define WATCH_SLOTS 3
#define WATCH_DRIVES 8u // in step with native.blood
