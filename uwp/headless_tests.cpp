// SPDX-License-Identifier: GPL-3.0-or-later
#include "runtime_api.h"
#include "frame_bridge.h"
#include <cstdio>
#include <cstdlib>
#include <sys/mman.h>
#include "msr/msr.h"
extern "C" {
#include "gpu.h"
#include "input.h"
extern unsigned g_vid_presented;
uint8_t *g_mem;
}
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "headless: failed line %d: %s\n", __LINE__, #x); std::abort(); } } while (0)
static ScreenSource top, bottom;
static unsigned composed, decoded, presses[2], holds[2], releases[2];
static double last_clock;
extern "C" int gsp_screens(ScreenSource *t, ScreenSource *b) { *t = top; *b = bottom; return top.valid || bottom.valid; }
extern "C" uint32_t input_buttons(void) { return 1; }
extern "C" void msr_set_single(int on) { CHECK(on == 0); }
extern "C" void msr_compose(const uint8_t *pixels, double now, unsigned buttons, float ww, float wh, MsrFrame *) {
    ++composed;
    CHECK(now >= last_clock); last_clock = now;
    CHECK(buttons == 1 && ww == 400 && wh == 480);
    if (pixels) {
        ++decoded;
        CHECK(pixels[0] == 0x12 && pixels[1] == 0x34 && pixels[2] == 0x56 && pixels[3] == 255);
        CHECK(pixels[(239 * 320) * 4] == 0x78); // rotated bottom row
    }
}
extern "C" void msr_trigger(int which) { CHECK(decoded > 0); ++presses[which]; }
extern "C" void msr_trigger_hold(int which, int down) { down ? ++holds[which] : ++releases[which]; }
int main() {
    // Mirror the runtime's actual 4 GiB guest mapping. Only one small linear
    // region is writable; any mistaken access outside it faults immediately.
    static_assert(sizeof(size_t) >= 8, "headless runtime needs a 64-bit host");
    const size_t memory_size = size_t{1} << 32;
    void *reservation = mmap(nullptr, memory_size, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    CHECK(reservation != MAP_FAILED);
    g_mem = static_cast<uint8_t *>(reservation);
    CHECK(mprotect(g_mem + VA_LINEAR, 1024 * 1024, PROT_READ | PROT_WRITE) == 0);
    msr_uwp_reset(); CHECK(video_init(1) == 0);
    CHECK(video_frame() == 1 && composed == 1 && decoded == 0);
    top = {VA_LINEAR, 0, 1, 1, 0};
    bottom = {VA_LINEAR + 0x80000, 0, 1, 1, 0};
    g_mem[bottom.addr + 239 * 3] = 0x56;
    g_mem[bottom.addr + 239 * 3 + 1] = 0x34;
    g_mem[bottom.addr + 239 * 3 + 2] = 0x12;
    g_mem[bottom.addr + 2] = 0x78;
    msr::uwp::set_pad({1, 0, 0, 3});
    CHECK(video_frame() == 1 && decoded == 1 && g_vid_presented == 1);
    CHECK(msr::uwp::latest_frame().width == 400);
    CHECK(presses[0] == 1 && presses[1] == 1 && holds[0] == 1 && holds[1] == 1);
    CHECK(video_frame() == 1 && presses[0] == 1 && presses[1] == 1);
    msr::uwp::set_pad({});
    CHECK(video_frame() == 1 && releases[0] == 1 && releases[1] == 1);
    bottom.addr = 0x100; // outside both allowed mappings: must never read it
    const unsigned before = decoded;
    CHECK(video_frame() == 1 && decoded == before);
    const unsigned before_stop = composed;
    msr_uwp_request_stop();
    CHECK(video_frame() == 0 && composed == before_stop);
    video_shutdown();
    CHECK(munmap(reservation, memory_size) == 0); g_mem = nullptr;
    std::puts("headless backend: passed");
}
