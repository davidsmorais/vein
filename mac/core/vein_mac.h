// The declarations that the macOS helpers share.
#pragma once
#import <AppKit/AppKit.h>
#include "../../posix/posix.h"

// core.m
NSString *text_of(const uint8_t *s, size_t n);
NSArray<NSString *> *texts_of(const uint8_t *list, size_t n); // a NUL separated list
NSArray<NSURL *> *urls_of(const uint8_t *list, size_t n);
void blob_put_path(Blob *b, NSURL *url);
uint64_t handle_of(Blob *b);
uint32_t code_of(NSError *error); // in the numbers that `error_text` in src/native/errors.blood knows, never 0
NSWindow *main_window(void); // use these two only on the main thread. They are nil before there is a window
NSView *main_view(void);

// files/copy.c
void fail_put(Blob *failures, const char *path, uint32_t code);

// files/watch.m
void watch_start(void);
void watch_stop(void);

// desktop/
void drop_target_start(void);
void title_bar_start(void);
void title_bar_stop(void);
void open_stop(void);
void system_colors_start(void);
void system_colors_stop(void);

// network/
void connect_stop(void);
