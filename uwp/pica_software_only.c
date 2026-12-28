/* The software PICA pipeline is authoritative in the UWP bridge. Keep the
 * renderer hooks used by GX/state/profiling without linking a graphics API.
 * Transfers return 0 so gsp.c performs its real CPU implementation. */
#include "pica_int.h"
#include "msr/msr.h"
#include "runtime_api.h"
#include <stdio.h>
#include <stdlib.h>

#ifndef MSR_UWP_BRIDGE
#error pica_software_only.c belongs to the UWP bridge target
#endif

unsigned long long g_prof_hash_ns, g_prof_wb_ns, g_prof_flush_ns;
unsigned long long g_prof_draw_ns, g_prof_list_ns, g_prof_fence_ns, g_prof_tex_ns;
unsigned long long g_prof_wait_why[5];
unsigned long long g_vk_hash_bytes, g_vk_hash_skipped;
unsigned long long g_vk_draws, g_vk_batches, g_vk_uploads, g_vk_tex_uploads;
unsigned long long g_vk_passes, g_vk_gpu_us, g_vk_wait_us, g_vk_flush_us, g_vk_verts, g_vk_idx;
unsigned long long g_vk_gpu_depth_us, g_vk_gpu_flat_us, g_vk_passes_flat;
unsigned g_vk_target_fetches, g_vsgen_compiled, g_vsgen_failed;

/* main.c's watchdog also runs in software mode; there is no Vulkan device
 * whose loss it can report. Device loss of the D3D12 host is handled there. */
const char *vk_diag_lost_where(void) { return NULL; }

uint64_t prof_ns(void) {
    return (uint64_t)(msr_uwp_clock_seconds() * 1000000000.0);
}

int pica_vk_enabled(void) { return 0; }
int pica_vk_gpu_vs(void) { return 0; }
int pica_vk_vs_ready(void) { return 0; }
int pica_vk_npipes(void) { return 0; }
int pica_vk_preloading(void) { return 0; }
int pica_vk_preload_progress(int *done, int *all) {
    if (done) *done = 0;
    if (all) *all = 0;
    return 0;
}
void pica_vk_quality(int resolution, int aniso) { (void)resolution; (void)aniso; }
void pica_vk_preload(int on) { (void)on; }
void pica_vk_seed_dirty(void) {}
void pica_vk_saves_wait(void) {}
void pica_vk_flush(void) {}
void pica_vk_state_reset(void) {}
void pica_vk_sync_ready(void) {}
void pica_vk_sync_all(void) {}
void pica_vk_scan_lock(int on) { (void)on; }

void pica_vk_filled(uint32_t start, uint32_t end, uint32_t value, uint32_t width) {
    (void)start; (void)end; (void)value; (void)width;
}
void pica_vk_sync_range(uint32_t start, uint32_t end) { (void)start; (void)end; }
void pica_vk_discard_range(uint32_t start, uint32_t end) { (void)start; (void)end; }
void pica_vk_alias_discard(uint32_t start, uint32_t end) { (void)start; (void)end; }
void pica_vk_gx_reads(uint32_t start, uint32_t end) { (void)start; (void)end; }
void pica_vk_scanout_invalidate(uint32_t start, uint32_t end) { (void)start; (void)end; }

int pica_vk_texture_copy(uint32_t in, uint32_t out, uint32_t size, uint32_t in_line, uint32_t out_line) {
    (void)in; (void)out; (void)size; (void)in_line; (void)out_line;
    return 0;
}
int pica_vk_transfer_gpu(uint32_t in, uint32_t out, uint32_t in_dim, uint32_t out_dim, uint32_t flags) {
    (void)in; (void)out; (void)in_dim; (void)out_dim; (void)flags;
    return 0;
}
int pica_vk_display_transfer(uint32_t in, uint32_t out, uint32_t in_dim, uint32_t out_dim, uint32_t flags) {
    (void)in; (void)out; (void)in_dim; (void)out_dim; (void)flags;
    /* This game hook precedes the hardware check in pica_vk.c as well. */
    msr_bottom_frame();
    return 0;
}
int pica_vk_bottom_pixels(uint32_t addr, uint8_t *out) { (void)addr; (void)out; return 0; }

void pica_vk_draw(const Vtx *vcache, const uint32_t *vlist_index, const uint32_t *vlist_slot, uint32_t nvlist,
                  const uint32_t *slots, uint32_t n, int topo) {
    (void)vcache; (void)vlist_index; (void)vlist_slot; (void)nvlist;
    (void)slots; (void)n; (void)topo;
    /* pica_sw.c must choose its rasterizer after pica_vk_enabled() returns 0.
     * Treat a violated contract as an error instead of silently losing draws. */
    fputs("native: hardware draw called in the software-only runtime\n", stderr);
    abort();
}
