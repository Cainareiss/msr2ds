// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

// Host owns creation. The backend retains its own reference to ID3D12Device
// and uses an independent compute queue. Pass NULL before replacing the device.
void msr_pica_set_device(void *device);
// Queue/PSO creation is deferred to the first submission on the GX thread.
int msr_pica_available(void);

// Internal, trusted PICA packets only: the packer must bound shader offsets.
// Input and target are DWORD-sized buffers. Target supplies the initial color
// and depth data. On failure its bytes are unchanged for CPU replay.
int msr_pica_dispatch(const void *input, size_t input_bytes, void *target,
                     size_t target_bytes, unsigned groups_x, unsigned groups_y);

#ifdef __cplusplus
}
#endif
