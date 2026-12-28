// SPDX-License-Identifier: GPL-3.0-or-later
#include "gpu.h"
#include "runtime_api.h"
#include <assert.h>
#include <string.h>
static uint8_t dummy;
uint8_t *g_mem = &dummy;
static ScreenSource source;
static MsrUwpHid pad;
static int stop, published, presses[2], holds[2];
int gsp_screens(ScreenSource *top, ScreenSource *bottom) { *top = source; memset(bottom, 0, sizeof *bottom); return 1; }
int msr_uwp_publish_scanout(const uint8_t *mem, size_t size, uint32_t addr, uint32_t stride, uint32_t fmt, int valid, unsigned width) {
    assert(mem == g_mem && size == ((size_t)1 << 32) && addr == source.addr && stride == source.stride);
    assert(fmt == source.format && valid && width == 400);
    ++published; return 1;
}
MsrUwpHid msr_uwp_get_hid(void) { return pad; }
int msr_uwp_stop_requested(void) { return stop; }
void msr_trigger(int i) { assert(i >= 0 && i < 2); ++presses[i]; }
void msr_trigger_hold(int i, int down) { assert(i >= 0 && i < 2); holds[i] = down; }
int video_init(int);
int video_frame(void);
void video_shutdown(void);
int main(void) {
    assert(video_init(1) == 0);
    source = (ScreenSource){VA_LINEAR, 960, 0, 1, 0};
    pad.triggers = 1;
    assert(video_frame() && published == 1 && presses[0] == 1 && holds[0]);
    assert(video_frame() && presses[0] == 1);
    source.addr = 0xfffffff0u; pad.triggers = 3;
    assert(video_frame() && published == 2 && presses[1] == 1 && holds[1]);
    source.addr = VA_VRAM; source.stride = 1;
    assert(video_frame() && published == 2);
    source.stride = 960; source.format = 7;
    assert(video_frame() && published == 2);
    stop = 1;
    assert(!video_frame());
    video_shutdown();
    assert(!holds[0] && !holds[1]);
}
