// SPDX-License-Identifier: GPL-3.0-or-later
#include "frame_bridge.h"
#include <mutex>
#include <utility>
namespace msr::uwp {
namespace {
std::mutex lock;
Frame frame;
HidState pad{};
}
bool publish_scanout(const std::uint8_t* memory, std::size_t size, Scanout source, unsigned width) {
    if (!width || width > 400) return false;
    Frame next;
    next.width = width;
    next.rgba.resize(std::size_t(width) * 240 * 4);
    if (!decode_scanout(memory, size, source, width, next.rgba.data(), next.rgba.size())) return false;
    std::lock_guard<std::mutex> guard(lock);
    frame = std::move(next);
    return true;
}
void clear_frame() { std::lock_guard<std::mutex> guard(lock); frame = {}; }
Frame latest_frame() { std::lock_guard<std::mutex> guard(lock); return frame; }
void set_pad(HidState state) { std::lock_guard<std::mutex> guard(lock); pad = state; }
HidState latest_pad() { std::lock_guard<std::mutex> guard(lock); return pad; }
}
