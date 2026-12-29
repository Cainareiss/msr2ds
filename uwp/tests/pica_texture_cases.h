// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "../pica_batch.h"
#include <cstdio>
#include <cstring>

// The harness maps textureMemory at guest physical address 0x20000000.
// Each check compares the full output of the compute dispatch against
// pica_sw.c. Nearest at the 16x16 pixel centers visits every texel once.
template<class Check>
void testTextures(MsrPicaDraw& d, uint32_t* r, MsrScreenVertex* vertices,
                  uint8_t* textureMemory, Check check) {
    const MsrPicaDraw initial = d;
    uint32_t savedRegs[768];
    MsrScreenVertex savedVertices[6];
    std::memcpy(savedRegs, r, sizeof savedRegs);
    std::memcpy(savedVertices, vertices, sizeof savedVertices);
    constexpr unsigned dimReg[] = {0x82, 0x92, 0x9a};
    constexpr unsigned formatReg[] = {0x8e, 0x96, 0x9e};
    constexpr unsigned stride = 1024;
    for (unsigned unit = 0; unit < 3; ++unit) {
        d.textures[unit] = textureMemory + unit * stride;
        const unsigned dim = dimReg[unit];
        r[dim - 1] = 0xc53b62d4u;
        r[dim] = (16u << 16) | 16u;
        r[dim + 1] = 0;
        r[dim + 3] = (0x20000000u + unit * stride) >> 3;
        r[formatReg[unit]] = 0;
        // Distinct RGB channels, alpha, odd nibbles and RGB8 word crossings.
        for (unsigned i = 0; i < stride; ++i)
            textureMemory[unit * stride + i] = uint8_t(i * 173 + (i >> 3) * 11 + unit * 69);
    }
    const auto coords = [&](unsigned unit, float scale, float du, float dv) {
        for (unsigned v = 0; v < 6; ++v) {
            vertices[v].a[4 + unit * 2] = vertices[v].x * scale / 16.f + du;
            vertices[v].a[5 + unit * 2] = vertices[v].y * scale / 16.f + dv;
        }
    };
    const auto selectUnit = [&](unsigned unit) {
        r[0x80] = 1u << unit;
        r[0xc0] = (3u + unit) * 0x10001u; // replace RGB and alpha from this unit
        r[0xc1] = r[0xc2] = r[0xc4] = 0;
    };
    selectUnit(0);
    coords(0, 1.f, 0.f, 0.f);
    for (unsigned fmt = 0; fmt < 14; ++fmt) {
        r[0x8e] = fmt;
        if (fmt >= 12) {
            // 16 ETC1 blocks. Alternate flip and differential flags with
            // channels that stay in [0,31] after signed delta application.
            for (unsigned i = 0; i < 16; ++i) {
                const uint32_t hi = (12u << 27) | (6u << 24) | (18u << 19) | (2u << 16) |
                                    (24u << 11) | (4u << 8) | ((i & 7u) << 5) |
                                    ((7u - (i & 7u)) << 2) | (i & 3u);
                const uint32_t block[] = {0x01234567u, 0x89abcdefu, 0x33cc5a5au, hi};
                const unsigned bytes = fmt == 12 ? 8u : 16u;
                std::memcpy(textureMemory + i * bytes, block + (fmt == 12 ? 2 : 0), bytes);
            }
        }
        char label[48];
        std::snprintf(label, sizeof label, "texture format %u / nearest", fmt);
        check(label, 0);
    }

    // Test negative coordinates and distinct S/T handling at the borders.
    selectUnit(1);
    coords(1, 2.f, -0.515625f, -0.484375f);
    for (unsigned mode = 0; mode < 4; ++mode) {
        r[0x93] = (mode << 12) | (((mode + 1) & 3u) << 8) | 2u;
        char label[48];
        std::snprintf(label, sizeof label, "bilinear wrap %u", mode);
        check(label, 1);
    }
    selectUnit(2);
    coords(2, 1.f, 0.f, 0.f);
    r[0x9b] = (2u << 12) | (3u << 8);
    check("texture 2 uses UV2", 0);
    r[0x80] |= 1u << 13;
    check("texture 2 uses UV1", 0);

    d = initial;
    std::memcpy(r, savedRegs, sizeof savedRegs);
    std::memcpy(vertices, savedVertices, sizeof savedVertices);
}
