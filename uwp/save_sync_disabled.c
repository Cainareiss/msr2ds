/* Cloud transport is not ported to UWP yet. Local game saves remain in fs.c. */
#include "../native/runtime/recomp_saves/recomp_saves_c.h"
#include <string.h>
int msr_save_sync_start(const char *dir, int input_none) { (void)dir; (void)input_none; return 0; }
void msr_save_sync_where(const char *path) { (void)path; }
int recomp_saves_start(const RecompSavesSetup *setup) { (void)setup; return 0; }
int recomp_saves_active(void) { return 0; }
void recomp_saves_before_boot(void) {}
void recomp_saves_write_begin(void) {}
void recomp_saves_write_end(void) {}
void recomp_saves_saved(void) {}
void recomp_saves_finish(void) {}
void recomp_saves_status(RecompSavesStatus *out) { if (out) { memset(out, 0, sizeof *out); out->phase = RECOMP_SAVES_OFF; } }
void recomp_saves_keep_local(void) {}
void recomp_saves_use_server(void) {}
void recomp_saves_retry(void) {}
void recomp_saves_pause(void) {}
void recomp_saves_resume(void) {}
