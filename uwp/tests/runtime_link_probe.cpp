// SPDX-License-Identifier: GPL-3.0-or-later
// Compile/link probe only. This is not an implementation of the game runtime.
#include "../runtime_api.h"

#ifndef MSR_UWP_LINK_PROBE
#error This source is restricted to the runtime-link CI probe.
#endif

extern "C" int msr_uwp_game_main(int, char**) {
    // Never report successful game execution if this test binary is launched.
    return -1;
}
