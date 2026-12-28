// SPDX-License-Identifier: GPL-3.0-or-later
#include "runtime_api.h"
#include "frame_bridge.h"
#include "scanout.h"
#include <atomic>
#include <chrono>
namespace { std::atomic<bool> stopping{false}; }
extern "C" int msr_uwp_decode_scanout(const uint8_t* memory, size_t size,
    uint32_t address, uint32_t stride, uint32_t format, int valid, unsigned width,
    uint8_t* rgba, size_t rgba_size) {
    return msr::uwp::decode_scanout(memory, size, {address, stride, format, valid != 0}, width,
                                   rgba, rgba_size) ? 1 : 0;
}
extern "C" int msr_uwp_publish_scanout(const uint8_t* memory, size_t size,
    uint32_t address, uint32_t stride, uint32_t format, int valid, unsigned width) {
    return msr::uwp::publish_scanout(memory, size, {address, stride, format, valid != 0}, width) ? 1 : 0;
}
extern "C" MsrUwpHid msr_uwp_get_hid(void) {
    const auto h = msr::uwp::latest_pad();
    return {h.buttons, h.x, h.y, h.triggers};
}

extern "C" void msr_uwp_reset(void) {
    stopping.store(false);
    msr::uwp::set_pad({});
    msr::uwp::clear_frame();
}
extern "C" void msr_uwp_request_stop(void) { stopping.store(true); }
extern "C" int msr_uwp_stop_requested(void) { return stopping.load() ? 1 : 0; }
extern "C" double msr_uwp_clock_seconds(void) {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

