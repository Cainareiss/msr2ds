// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <d3d12.h>

namespace msr::uwp::dx12 {
// Xbox Series X|S exposes feature level 11.0 to UWP Direct3D 12 clients.
// This is a capability level of the D3D12 API, not a Direct3D 11 backend.
inline constexpr D3D_FEATURE_LEVEL minimum_feature_level = D3D_FEATURE_LEVEL_11_0;
using DeviceFactory = decltype(&D3D12CreateDevice);

inline HRESULT create_device(IUnknown* adapter, ID3D12Device** device,
                             DeviceFactory factory = &D3D12CreateDevice) {
    return factory(adapter, minimum_feature_level, __uuidof(ID3D12Device),
                   reinterpret_cast<void**>(device));
}
}
