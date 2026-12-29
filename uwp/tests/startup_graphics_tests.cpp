// SPDX-License-Identifier: GPL-3.0-or-later
// Exercises the host's actual device request against the documented UWP limit.
#include "../dx12_requirements.h"
#include <dxgi.h>
#include <cstdio>
#include <stdexcept>

namespace {
struct Request {
    unsigned calls = 0;
    IUnknown* adapter = nullptr;
    D3D_FEATURE_LEVEL minimum{};
    IID iid{};
} request;
alignas(void*) unsigned char device_token[sizeof(void*)]{};

HRESULT WINAPI limited_factory(IUnknown* adapter, D3D_FEATURE_LEVEL minimum,
                                REFIID iid, void** result) {
    ++request.calls;
    request.adapter = adapter;
    request.minimum = minimum;
    request.iid = iid;
    if (result) *result = nullptr;
    if (iid != __uuidof(ID3D12Device)) return E_NOINTERFACE;
    if (minimum > D3D_FEATURE_LEVEL_11_0) return DXGI_ERROR_UNSUPPORTED;
    if (result) *result = device_token;
    return result ? S_OK : S_FALSE;
}

HRESULT WINAPI unavailable_factory(IUnknown*, D3D_FEATURE_LEVEL, REFIID, void** result) {
    if (result) *result = nullptr;
    return E_ACCESSDENIED;
}

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
}

int main() {
    try {
        // Control: the former host request fails on this same restricted device.
        ID3D12Device* device = nullptr;
        const auto old = limited_factory(nullptr, D3D_FEATURE_LEVEL_12_0,
            __uuidof(ID3D12Device), reinterpret_cast<void**>(&device));
        require(old == DXGI_ERROR_UNSUPPORTED && !device, "12.0 control did not fail");

        request = {};
        // Token is passed through to the injected factory, never dereferenced.
        auto* adapter = reinterpret_cast<IUnknown*>(device_token);
        auto hr = msr::uwp::dx12::create_device(adapter, &device, limited_factory);
        require(hr == S_OK && device == reinterpret_cast<ID3D12Device*>(device_token),
            "host request rejected by the Xbox UWP feature-level fixture");
        require(request.calls == 1 && request.adapter == adapter,
            "device factory or adapter was substituted");
        require(request.minimum == D3D_FEATURE_LEVEL_11_0,
            "host requires a feature level beyond the Xbox UWP contract");
        require(request.iid == __uuidof(ID3D12Device), "request is not an ID3D12Device");

        hr = msr::uwp::dx12::create_device(nullptr, nullptr, limited_factory);
        require(hr == S_FALSE, "null-output device probe result was changed");
        hr = msr::uwp::dx12::create_device(nullptr, &device, unavailable_factory);
        require(hr == E_ACCESSDENIED && !device, "factory failure was hidden");
        std::puts("PASS DX12 startup: legacy 12.0 rejected, shared 11.0 request accepted, ID3D12Device and HRESULT preserved");
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "DX12 startup test failed: %s\n", e.what());
        return 1;
    }
}
