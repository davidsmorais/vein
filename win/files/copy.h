// What copying and checking the copies share.
#pragma once
#include "../core/vein_win.h"

#define COPY_DIFFERS 9003u // ERR_DIFFERENT in errors.blood

uint32_t vein_cancelled(void);
void add_checked(uint64_t bytes); // progress of reading a copy back

// verify.c.
uint32_t verify_copy(const wchar_t *from, const wchar_t *to);
