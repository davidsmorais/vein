// The program looks for a newer version, and the user replaces the program manually.
#include "../../posix/posix.h"

uint32_t vein_update_can(void) { return 0; }
uint64_t vein_update_install(const uint8_t *version, size_t n) { (void)version; (void)n; return update_reply('E', "Download the new version from GitHub."); }
uint32_t vein_update_restart(void) { return NOT_SUPPORTED; }
void vein_update_settle(void) {}
