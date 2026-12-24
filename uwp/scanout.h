// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstddef>
#include <cstdint>

namespace msr::uwp {
// Addresses are offsets into the runtime's guest memory buffer, as in ScreenSource.
struct Scanout {
    std::uint32_t address, stride, format;
    bool valid;
};
// Converts the rotated 3DS LCD scanout to top-down RGBA8. Returns false for
// invalid input without reading outside guest memory. Output is width * 240 pixels.
bool decode_scanout(const std::uint8_t* memory, std::size_t memory_size,
                    Scanout source, unsigned width, std::uint8_t* rgba,
                    std::size_t rgba_size);
}
