/* A hosted runtime does not open the desktop launcher or its web/report UI. */
#include <stdio.h>

#ifndef MSR_UWP_BRIDGE
#error launcher_headless.c belongs to the UWP bridge target
#endif

static int unavailable(void) {
    fputs("native: the bridge requires --play with a game dump and an AOT module; the desktop launcher is unavailable\n", stderr);
    return 1;
}
int msr_launcher_main(int may_skip) { (void)may_skip; return unavailable(); }
int msr_launcher_direct(void) { return unavailable(); }
int msr_launcher_play_args(int direct, const char *const **argv) {
    (void)direct;
    if (argv) *argv = NULL;
    return 0;
}
void msr_launcher_play_ran(void) {}
int msr_launcher_moving(void) { return 0; }
void msr_launcher_action(int kind, const char *text) { (void)kind; (void)text; }
void msr_report_game_start(const char *user_dir) { (void)user_dir; }
void msr_report_tick(void) {}
void msr_report_stop(void) {}
