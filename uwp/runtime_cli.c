// SPDX-License-Identifier: GPL-3.0-or-later
// Desktop diagnostic entry point for the headless runtime configuration.
#include "runtime_api.h"
int main(int argc, char **argv) {
    msr_uwp_reset();
    return msr_uwp_game_main(argc, argv);
}
