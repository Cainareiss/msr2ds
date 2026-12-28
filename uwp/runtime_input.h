// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "runtime_api.h"
// Merge the Xbox HID snapshot before the runtime applies its input-blocking
// and menu navigation rules. Axes are in 3DS circle-pad units (-156..156).
static inline void msr_uwp_merge_input(MsrUwpHid pad, int menu,
                                       uint32_t *buttons, int *x, int *y) {
    uint32_t b = pad.buttons;
    if (menu) {
        uint32_t ab = b & 3u;
        b &= ~3u;
        if (ab & 1u) b |= 2u;
        if (ab & 2u) b |= 1u;
    }
    *buttons |= b;
    if (!*x && !*y) {
        *x = pad.x < -156 ? -156 : pad.x > 156 ? 156 : pad.x;
        *y = pad.y < -156 ? -156 : pad.y > 156 ? 156 : pad.y;
    }
}
