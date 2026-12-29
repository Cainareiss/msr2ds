// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

// Post-clip vertices, including perspective-divided attributes, from pica_sw.c.
typedef struct MsrScreenVertex {
    float x, y, z, iw, a[18];
} MsrScreenVertex;

typedef struct MsrPicaDraw {
    uint32_t width, height, cfmt, dfmt;
    uint8_t *color, *depth;
    const uint32_t *regs, *fog, *light;
    const uint8_t *textures[3];
    const MsrScreenVertex *vertices;
    size_t triangles;
} MsrPicaDraw;

// Serialized by the PICA command list lock. A 0 return always drains any
// previous draws. The caller must then rasterize this draw in software.
int msr_pica_submit(const MsrPicaDraw *draw);
void msr_pica_flush(void);
void msr_pica_before_read(const uint8_t *address, size_t length);
uint64_t msr_pica_completed_draws(void);
uint64_t msr_pica_completed_batches(void);
void msr_pica_log_stats(void);
// Reference path for device loss, and for the differential test.
void msr_pica_replay(const MsrPicaDraw *draw);

#ifdef __cplusplus
}
#endif
