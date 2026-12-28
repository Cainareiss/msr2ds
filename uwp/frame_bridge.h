// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "scanout.h"
#include "pad.h"
#include <vector>
namespace msr::uwp {
// Copies a validated scanout into a thread-safe mailbox. The producer must keep
// guest memory stable for the duration of publish_scanout.
bool publish_scanout(const std::uint8_t* memory, std::size_t size, Scanout source, unsigned width);
struct Frame { unsigned width = 0; std::vector<std::uint8_t> rgba; };
Frame latest_frame();
void clear_frame();
void set_pad(HidState state);
HidState latest_pad();
}
