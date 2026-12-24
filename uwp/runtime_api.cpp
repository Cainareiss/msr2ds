// SPDX-License-Identifier: GPL-3.0-or-later
#include "runtime_api.h"
#include "frame_bridge.h"
extern "C" int msr_uwp_publish_scanout(const uint8_t* memory, size_t size,
    uint32_t address, uint32_t stride, uint32_t format, int valid, unsigned width) {
    return msr::uwp::publish_scanout(memory, size, {address, stride, format, valid != 0}, width) ? 1 : 0;
}
extern "C" MsrUwpHid msr_uwp_get_hid(void) {
    const auto h = msr::uwp::latest_pad();
    return {h.buttons, h.x, h.y};
}
