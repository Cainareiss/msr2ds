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
// Snapshot of the most recently polled controller, in 3DS HID format.
typedef struct MsrUwpHid { uint32_t buttons; int16_t x, y; } MsrUwpHid;
MsrUwpHid msr_uwp_get_hid(void);
#ifdef __cplusplus
}
#endif
