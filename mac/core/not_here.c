// The functions that macOS has no equivalent for, or does without this program. The window does not offer them.
#include "../../posix/posix.h"

// The menu, the jump list and the index of names of Windows.
void vein_shell_ask(const uint8_t *list, size_t n, uint32_t how) { (void)list; (void)n; (void)how; }
uint64_t vein_shell_take(void) { return 0; }
void vein_shell_run(uint32_t id) { (void)id; }
void vein_shell_end(void) {}
uint64_t vein_jump(const uint8_t *favs, size_t fn, const uint8_t *recent, size_t rn, const uint8_t *words, size_t wn) { (void)favs; (void)fn; (void)recent; (void)rn; (void)words; (void)wn; return 0; }
uint64_t vein_index_open(void) { return 0; }
void vein_index_close(uint64_t h) { (void)h; }
void vein_index_forget(void) {}
uint32_t vein_index_growing(uint64_t h) { (void)h; return 0; }
uint64_t vein_index_find(uint64_t h, const uint8_t *needle, size_t n, uint32_t hidden, uint32_t most, uint64_t *at) { (void)h; (void)needle; (void)n; (void)hidden; (void)most; (void)at; return 0; }

// The replacement of the Open and Save dialogs of other programs.
uint64_t vein_pick_request(void) { return 0; }
void vein_pick_place(uint64_t owner) { (void)owner; }
void vein_pick_end(uint32_t code, const uint8_t *answer, size_t n) { (void)code; (void)answer; (void)n; }
void vein_uploads_tidy(void) {}
uint32_t vein_clip_has_image(void) { return 0; }
uint64_t vein_clip_text(void) { return 0; }
uint64_t vein_clip_image(void) { return 0; }
uint64_t vein_snip(void) { return 0; }
uint64_t vein_fetch(const uint8_t *url, size_t n) { (void)url; (void)n; return 0; }

// The default program for folders.
uint32_t vein_default_state(void) { return 0; }
uint32_t vein_default_set(uint32_t which, uint32_t on) { (void)which; (void)on; return NOT_SUPPORTED; }
void vein_default_refresh(void) {}
void vein_default_leave(void) {}
uint32_t vein_cli_set(uint32_t on) { (void)on; return NOT_SUPPORTED; }
uint32_t vein_elsewhere(const uint8_t *place, size_t n) { (void)place; (void)n; return 0; }

// macOS shows the contents of the Trash only to programs with access to the full disk. The program
// can
// still restore the files that it deleted most recently. See files/trash.m.
uint64_t vein_bin_list(void) { return 0; }
uint64_t vein_bin_erase(const uint8_t *list, size_t n) { (void)list; (void)n; return 0; }
uint32_t vein_bin_empty(void) { return NOT_SUPPORTED; }

// Drive letters, and the dialog that Windows has for network drives.
uint32_t vein_net_letters(void) { return 0; }
uint64_t vein_net_dialog(void) { return 0; }
