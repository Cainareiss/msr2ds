// SPDX-License-Identifier: GPL-3.0-or-later
// CPU scanout reads guest memory after PICA rasterization (D3D12 compute or
// CPU). The UWP host owns the swap chain and presents the published RGBA frame.
#include "gpu.h"
#include "input.h"
#include "runtime_api.h"
#include "msr/msr.h"
#include <vulkan/vulkan.h> /* types for the disabled Vulkan backend's link interface */
#ifdef MSR_UWP_PACKAGED
#include <SDL3/SDL.h>
#endif
#include <stdio.h>
#include <string.h>

typedef struct SDL_Window SDL_Window;
int g_vk_attachment_none, g_vk_driver_id;
uint32_t g_vk_driver_version;
unsigned g_vid_gx_kept, g_vid_acquire_fail, g_vid_present_fail, g_vid_presented;
int g_vid_last_err;
double g_vid_wait_fence, g_vid_wait_acquire, g_vid_wait_present;
double g_vid_gap_min, g_vid_gap_max, g_vid_wait_queue_gx;
static int resolution = 1, aniso = 1, vsync = 1, fullscreen = 1;
static const char *end_reason;
static uint32_t trigger_state;
static uint8_t bottom_pixels[320 * 240 * 4];

static int scanout_in_ram(ScreenSource s, unsigned width) {
    static const unsigned bpp[] = {4, 3, 2, 2, 2, 0, 0, 0};
    unsigned bytes = bpp[s.format & 7];
    if (!s.valid || !bytes || !s.addr || !width) return 0;
    uint64_t column = 240u * bytes, stride = s.stride ? s.stride : column;
    uint64_t end = (uint64_t)s.addr + (width - 1u) * stride + column;
    if (stride < column) return 0;
    // Only the runtime's linear heap and VRAM mappings may be scanned out.
    return (s.addr >= VA_LINEAR && end <= (uint64_t)VA_LINEAR + 0x08000000u) ||
           (s.addr >= VA_VRAM && end <= (uint64_t)VA_VRAM + 0x00600000u);
}
static void update_triggers(uint32_t next) {
    for (unsigned i = 0; i < 2; ++i) {
        uint32_t bit = 1u << i;
        if ((next ^ trigger_state) & bit) {
            msr_trigger_hold((int)i, (next & bit) != 0);
            if (next & bit) msr_trigger((int)i);
        }
    }
    trigger_state = next;
}
int video_init(int scale) { (void)scale; end_reason = NULL; trigger_state = 0; return 0; }
int video_frame(void) {
    if (msr_uwp_stop_requested()) return 0;
    ScreenSource top = {0}, bottom = {0};
    gsp_screens(&top, &bottom);
    // The compositor also classifies menus/HUD, switches A/B bindings, and
    // tracks the touch targets used by LT/RT. It must run even in top-only mode.
    const uint8_t *bottom_rgba = NULL;
    if (g_mem && scanout_in_ram(bottom, 320) &&
        msr_uwp_decode_scanout(g_mem, (size_t)1 << 32, bottom.addr,
                              bottom.stride, bottom.format, bottom.valid, 320,
                              bottom_pixels, sizeof bottom_pixels))
        bottom_rgba = bottom_pixels;
    MsrFrame frame = {0};
    msr_set_single(0);
    msr_compose(bottom_rgba, msr_uwp_clock_seconds(), input_buttons(), 400.f, 480.f, &frame);
    update_triggers(msr_uwp_get_hid().triggers);
    if (g_mem && scanout_in_ram(top, 400)) {
        if (msr_uwp_publish_scanout(g_mem, (size_t)1 << 32, top.addr,
                                    top.stride, top.format, top.valid, 400))
            ++g_vid_presented;
    }
    return 1;
}
const char *video_end_reason(void) { return end_reason; }
void video_shutdown(void) {
    update_triggers(0);
#ifdef MSR_UWP_PACKAGED
    // main has already stopped the DSP thread from querying this stream.
    SDL_QuitSubSystem(SDL_INIT_AUDIO);
#endif
}
void video_explain(const char *log) { fprintf(stderr, "UWP bridge: see %s\n", log ? log : "log"); }
void video_keep_crashed_log(const char *log) { (void)log; }
int video_game_ended_opening(void) { return 0; }
void video_forget_ended_opening(void) {}
int video_gl(void) { return 0; }
SDL_Window *video_window(void) { return NULL; }
void video_show(int on) { (void)on; }
void video_set_fps(int fps) { (void)fps; }
void video_set_fullscreen(int on) { fullscreen = !!on; }
void video_set_vsync(int on) { vsync = !!on; }
void video_set_resolution(int n) { resolution = n > 0 ? n : 1; }
void video_set_aniso(int n) { aniso = n > 0 ? n : 1; }
int video_fullscreen(void) { return fullscreen; }
int video_vsync(void) { return vsync; }
int video_resolution(void) { return resolution; }
int video_aniso(void) { return aniso; }
int video_filter_fsr(void) { return 0; }
const char *video_filter_text(void) { return "host"; }
int video_option(const char *name, const char *value) {
    // Accept the runtime's startup layout request. Other presentation options
    // remain unsupported until the host exposes them.
    if (name && value && !strcmp(name, "layout") &&
        (!strcmp(value, "single") || !strcmp(value, "stacked") || !strcmp(value, "top"))) return 0;
    return -1;
}
double video_display_hz(void) { return 60.0; }
int video_vblank_timing(double *period, double *vblank) { (void)period; (void)vblank; return 0; }
int video_stereo(void) { return 0; }
int video_split_possible(void) { return 0; }
void video_split_release(void) {}
int video_bottom_display(void) { return 0; }
void video_bottom_leased(int on) { (void)on; }
unsigned video_gpu_vendor(void) { return 0; }
const char *video_gpu_name(void) { return "Direct3D 12 host"; }
int video_gpu_memory(uint64_t *used, uint64_t *budget, uint64_t *size) {
    if (used) *used = 0;
    if (budget) *budget = 0;
    if (size) *size = 0;
    return 0;
}
int video_gpu_shape(uint64_t *heap) { if (heap) *heap = 0; return -1; }
int video_pad_connected(void) { return 0; }
uint32_t video_pad_in_use(void) { return 0; }
int video_pad_any_held(void) { return msr_uwp_get_hid().buttons != 0; }
unsigned video_pad_combo_held(void) { return 0; }
// Vulkan is never initialized in this backend. Fail closed if accidentally called.
int video_vk(VkPhysicalDevice *p, VkDevice *d, VkQueue *q, uint32_t *family) {
    (void)p; (void)d; (void)q; (void)family; return -1;
}
void video_queue_lock(void) {}
void video_queue_unlock(void) {}
int video_fence_kept(VkFence f) { (void)f; return 0; }
void video_fence_submitted(VkFence f) { (void)f; }
VkResult video_queue_submit(uint32_t n, const VkCommandBuffer *cbs, VkFence f) {
    (void)n; (void)cbs; (void)f; return VK_ERROR_INITIALIZATION_FAILED;
}

