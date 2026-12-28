// What the C files behind `native.blood` share.
#pragma once
#include <windows.h>
#include <stdint.h>

typedef struct Blob {
    size_t len, cap;
    uint8_t *data;
} Blob;

bool blob_put(Blob *b, const void *src, size_t n);
bool blob_put_wide(Blob *b, const wchar_t *w); // as UTF-8, with its NUL
Blob *blob_new(void);
void blob_drop(Blob *b);
uint32_t blood_err(uint32_t e);
wchar_t *widen(const uint8_t *s, size_t n);

extern HWND g_hwnd;
// This window stands in for another program's Open dialog.
extern bool g_picking;
