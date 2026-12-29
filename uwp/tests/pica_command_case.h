// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "../pica_batch.h"
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <vector>

extern "C" uint8_t *g_mem;
extern "C" void pica_run_buf(const uint8_t *buf, uint32_t va, uint32_t bytes);

// Exercise the guest command parser, indexed vertex fetch, PICA vertex shader,
// clipping, DX12 submission and automatic end-of-list flush as one operation.
inline void testPicaCommandList() {
    constexpr uint32_t width = 240, height = 400;
    constexpr uint32_t linearVA = 0x14020000, linearPA = 0x20020000;
    constexpr uint32_t vramVA = 0x1f200000, vramPA = 0x18200000;
    constexpr float vertices[][8] = {
        {}, // skipped by the index buffer
        {-.75f, -.75f, -.5f, 1, 1, .25f, .75f, 1},
        { .75f, -.75f, -.5f, 1, 1, .25f, .75f, 1},
        {-.75f,  .75f, -.5f, 1, 1, .25f, .75f, 1}
    };
    constexpr uint16_t indices[] = {1, 2, 3};
    std::memcpy(g_mem + linearVA, vertices, sizeof vertices);
    std::memcpy(g_mem + linearVA + sizeof vertices, indices, sizeof indices);
    std::memset(g_mem + vramVA, 0x5a, width * height * 4);

    std::vector<uint32_t> list;
    auto reg = [&](uint32_t id, uint32_t value) {
        list.push_back(value);
        list.push_back(0xf0000u | id); // write all four bytes
    };
    reg(0x11d, vramPA >> 3);
    reg(0x11e, width | ((height - 1) << 12));
    reg(0x117, 0); reg(0x113, 15); reg(0x114, 0); reg(0x115, 0);
    reg(0x041, 0x45e000); reg(0x043, 0x469000); // f24 viewport half-size 120 x 200
    reg(0x040, 0); reg(0x065, 0); reg(0x068, 0); reg(0x06d, 1);
    reg(0x100, 0); reg(0x102, 3); reg(0x104, 0); reg(0x107, 0xf00);
    reg(0x080, 0); reg(0x08f, 0); reg(0x0e0, 0);
    // Primary color in stage zero, previous result in all remaining stages.
    for (uint32_t base : {0xc0, 0xc8, 0xd0, 0xd8, 0xf0, 0xf8}) {
        reg(base, base == 0xc0 ? 0 : 0x000f000f);
        reg(base + 1, 0); reg(base + 2, 0); reg(base + 4, 0);
    }

    // Two float4 attributes per vertex, one loader with a 32-byte stride.
    reg(0x200, linearPA >> 3); reg(0x201, 0xff); reg(0x202, 1u << 28);
    reg(0x203, 0); reg(0x204, 0x10); reg(0x205, (2u << 28) | (32u << 16));
    for (uint32_t loader = 1; loader < 12; ++loader) reg(0x205 + 3 * loader, 0);
    reg(0x242, 1); reg(0x2bb, 0x10); reg(0x2bc, 0);
    reg(0x2bd, 3); reg(0x04f, 2);
    reg(0x050, 0x03020100); reg(0x051, 0x0b0a0908); // position, RGBA
    reg(0x2d5, 0); reg(0x2d6, (0x1bu << 5) | 15u); // xyzw, all channels
    reg(0x2ba, 0); reg(0x2cb, 0);
    reg(0x2cc, 0x13u << 26);                         // MOV o0, v0
    reg(0x2cc, (0x13u << 26) | (1u << 21) | (1u << 12)); // MOV o1, v1
    reg(0x2cc, 0x22u << 26);                         // END
    reg(0x227, 0x80000000u | uint32_t(sizeof vertices));
    reg(0x228, 3); reg(0x25e, 0); reg(0x22f, 1);    // DrawElements

    const auto draws = msr_pica_completed_draws();
    const auto batches = msr_pica_completed_batches();
    pica_run_buf(reinterpret_cast<const uint8_t *>(list.data()), linearVA + 0x1000,
                 uint32_t(list.size() * sizeof(uint32_t)));
    if (msr_pica_completed_draws() != draws + 1 || msr_pica_completed_batches() != batches + 1)
        throw std::runtime_error("PICA command list did not complete one DX12 draw");

    // Screen-space corners are (30,50), (210,50), (30,350). Read back the
    // guest framebuffer directly in top-down Morton order, including its alpha.
    auto pixel = [&](uint32_t x, uint32_t y) {
        y = height - 1 - y;
        const auto tile = (y / 8) * (width / 8) + x / 8;
        uint32_t morton = 0, rgba;
        for (unsigned bit = 0; bit < 3; ++bit) {
            morton |= ((x >> bit) & 1u) << (bit * 2);
            morton |= ((y >> bit) & 1u) << (bit * 2 + 1);
        }
        std::memcpy(&rgba, g_mem + vramVA + (tile * 64 + morton) * 4, sizeof rgba);
        return rgba;
    };
    constexpr uint32_t ink = 0xff40bfff, background = 0x5a5a5a5a;
    if (pixel(41, 62) != ink || pixel(176, 71) != ink || pixel(43, 308) != ink ||
        pixel(22, 78) != background || pixel(164, 189) != background || pixel(239, 399) != background)
        throw std::runtime_error("PICA command list triangle coverage or RGBA mismatch");
    std::puts("PASS PICA command list, indexed vertex program and 240x400 DX12 readback");
}
