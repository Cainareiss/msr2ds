// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <stdint.h>
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
// The runtime owns guest memory and must synchronize writes during this call.
// address is an offset into memory, not a host pointer. Returns 1 on success.
int msr_uwp_publish_scanout(const uint8_t* memory, size_t memory_size,
                           uint32_t address, uint32_t stride, uint32_t format,
                           int valid, unsigned width);
// Decode without publishing, e.g. the bottom screen used by menu/input state.
int msr_uwp_decode_scanout(const uint8_t* memory, size_t memory_size,
                          uint32_t address, uint32_t stride, uint32_t format,
                          int valid, unsigned width, uint8_t* rgba, size_t rgba_size);
// Snapshot of the most recently polled controller, in 3DS HID format.
typedef struct MsrUwpHid { uint32_t buttons; int16_t x, y; uint32_t triggers; } MsrUwpHid;
MsrUwpHid msr_uwp_get_hid(void);
// Reset only after the previous runtime has stopped.
void msr_uwp_reset(void);
void msr_uwp_request_stop(void);
int msr_uwp_stop_requested(void);
double msr_uwp_clock_seconds(void);
int msr_uwp_game_main(int argc, char** argv);
#ifdef __cplusplus
}
#endif

