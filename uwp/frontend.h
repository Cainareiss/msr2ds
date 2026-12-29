// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "launcher.h"
#include <cstdint>
#include <istream>
#include <vector>

namespace msr::uwp {
struct FrontendState {
    bool runtime_linked = false;
    int runtime_status = 0;
    bool gamepad_connected = false;
    std::uint32_t buttons = 0;
    bool game_data_missing = false;
    LauncherView launcher{};
};
struct FrontendBackdrop {
    unsigned width = 0, height = 0;
    std::vector<std::uint8_t> bgra;
};
// Portable capture helper. Accepts uncompressed 24/32-bit Windows BMP images.
// The UWP host uses WIC to load the packaged PNG into this same pixel format.
FrontendBackdrop load_frontend_bmp(std::istream& source);
// Opaque BGRA8, shared by the DX12 host and offscreen capture utility.
// This screen reports runtime state; it never starts or simulates a game.
void render_frontend(unsigned width, unsigned height,
                     std::vector<std::uint8_t>& pixels,
                     const FrontendState& state,
                     const FrontendBackdrop* backdrop = nullptr);
}
