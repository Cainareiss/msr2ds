// SPDX-License-Identifier: GPL-3.0-or-later
// Adapted from native/runtime/video.c (decode_screen).
#include "scanout.h"
#include <limits>

namespace msr::uwp {
bool decode_scanout(const std::uint8_t* memory, std::size_t size, Scanout s,
                    unsigned width, std::uint8_t* out, std::size_t out_size) {
    constexpr unsigned height = 240;
    constexpr unsigned bytes[] = {4, 3, 2, 2, 2, 0, 0, 0};
    const unsigned format = s.format & 7, bpp = bytes[format];
    if (!memory || !out || !s.valid || !s.address || !width || width > 400 || !bpp)
        return false;
    const std::size_t column = height * bpp;
    const std::size_t stride = s.stride ? s.stride : column;
    if (stride < column || out_size < std::size_t(width) * height * 4 || s.address > size)
        return false;
    const std::size_t remaining = size - s.address;
    if (remaining < column || (width - 1) > (remaining - column) / stride)
        return false;
    for (unsigned x = 0; x < width; ++x) {
        for (unsigned y = 0; y < height; ++y) {
            const auto* p = memory + s.address + std::size_t(x) * stride + (height - 1 - y) * bpp;
            auto* d = out + (std::size_t(y) * width + x) * 4;
            const unsigned v = bpp == 2 ? unsigned(p[0]) | unsigned(p[1]) << 8 : 0;
            switch (format) {
            case 0: d[0] = p[3]; d[1] = p[2]; d[2] = p[1]; break;
            case 1: d[0] = p[2]; d[1] = p[1]; d[2] = p[0]; break;
            case 2: d[0] = (v >> 11) << 3; d[1] = ((v >> 5) & 63) << 2; d[2] = (v & 31) << 3; break;
            case 3: d[0] = (v >> 11) << 3; d[1] = ((v >> 6) & 31) << 3; d[2] = ((v >> 1) & 31) << 3; break;
            case 4: d[0] = (v >> 12) * 17; d[1] = ((v >> 8) & 15) * 17; d[2] = ((v >> 4) & 15) * 17; break;
            }
            d[3] = 255;
        }
    }
    return true;
}
}
