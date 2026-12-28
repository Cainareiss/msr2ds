// SPDX-License-Identifier: GPL-3.0-or-later
#include "scanout.h"
#include "pad.h"
#include "runtime_api.h"
#include "runtime_input.h"
#include "frame_bridge.h"
#include <cassert>
#include <vector>
using namespace msr::uwp;
int main() {
    std::vector<std::uint8_t> mem(1 + 240 * 4 * 2), out(2 * 240 * 4);
    mem[1 + 239 * 4 + 3] = 42;
    mem[1 + 240 * 4 + 2] = 77;
    assert(decode_scanout(mem.data(), mem.size(), {1, 960, 0, true}, 2, out.data(), out.size()));
    assert(out[0] == 42 && out[3] == 255 && out[(239 * 2 + 1) * 4 + 1] == 77);
    assert(!decode_scanout(mem.data(), mem.size()-1, {1, 960, 0, true}, 2, out.data(), out.size()));
    assert(!decode_scanout(mem.data(), mem.size(), {1, 960, 7, true}, 2, out.data(), out.size()));
    assert(!decode_scanout(mem.data(), mem.size(), {1, 1, 0, true}, 2, out.data(), out.size()));
    assert(msr_uwp_publish_scanout(mem.data(), mem.size(), 1, 960, 0, 1, 2));
    auto frame = latest_frame();
    assert(frame.width == 2 && frame.rgba == out);
    assert(!msr_uwp_publish_scanout(mem.data(), 1, 1, 960, 0, 1, 2));
    assert(latest_frame().width == 2);
    set_pad({Start, 12, -34, 2});
    auto snapshot = msr_uwp_get_hid();
    assert(snapshot.buttons == Start && snapshot.x == 12 && snapshot.y == -34 && snapshot.triggers == 2);
    uint32_t buttons = 0;
    int x = 0, y = 0;
    msr_uwp_merge_input({B, 20, -30, 0}, 1, &buttons, &x, &y);
    assert(buttons == A && x == 20 && y == -30);
    msr_uwp_merge_input({0, 156, 156, 0}, 0, &buttons, &x, &y);
    assert(x == 20 && y == -30);
    assert(map_pad({West, 0, 0, 0, 0}, false).buttons == Y);
    assert(map_pad({North, 0, 0, 0, 0}, false).buttons == X);
    assert(map_pad({LT | RT, 0, 0, 0, 0}, false).triggers == 3);
    msr_uwp_request_stop();
    assert(msr_uwp_stop_requested());
    msr_uwp_reset();
    assert(!msr_uwp_stop_requested() && latest_frame().width == 0);
    auto h = map_pad({South | Menu, 1, 0, 0, 0}, false);
    assert((h.buttons & (B | Start)) == (B | Start) && h.x == 156);
    assert(map_pad({South, 0, 0, 0, 0}, true).buttons == A);
    assert(map_pad({0, 0.1, 0, 0, 1}, false).buttons == Up);
    assert(map_pad({0, 0.1, 0, 0, 0}, false).x == 0);
}
