// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <vector>

namespace msr::uwp {
struct FrontendState {
    bool runtime_linked = false;
    int runtime_status = 0;
    bool gamepad_connected = false;
    std::uint32_t buttons = 0;
};
// Diagnostic screen in opaque BGRA8. Shared by the DX12 host and the
// offscreen capture utility; it does not start or simulate a game runtime.
void render_frontend(unsigned width, unsigned height,
                     std::vector<std::uint8_t>& pixels,
                     const FrontendState& state);
}
