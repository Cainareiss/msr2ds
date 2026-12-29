// SPDX-License-Identifier: GPL-3.0-or-later
// A submission is a batch of ordered PICA triangles. The CPU owns the guest
// memory, so only publish the readback once the whole batch has completed.
#include "pica_device.h"
#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>
#include <utility>
#include "pica_shader.h"

namespace {
using Microsoft::WRL::ComPtr;
constexpr DWORD wait_limit_ms = 5000;

void report(const char *operation, HRESULT hr) {
    char message[160];
    std::snprintf(message, sizeof message,
        "PICA DX12: %s failed (0x%08lx), reverting to CPU rasterization.\n",
        operation, static_cast<unsigned long>(hr));
    OutputDebugStringA(message);
    std::fputs(message, stderr);
}

struct Buffer {
    ComPtr<ID3D12Resource> resource;
    UINT64 capacity = 0;

    HRESULT ensure(ID3D12Device *device, UINT64 bytes, D3D12_HEAP_TYPE type) {
        if (capacity >= bytes) return S_OK;
        UINT64 size = D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT;
        while (size < bytes) size *= 2;
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = type;
        heap.CreationNodeMask = heap.VisibleNodeMask = 1;
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        desc.Width = size;
        desc.Height = desc.DepthOrArraySize = desc.MipLevels = desc.SampleDesc.Count = 1;
        desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        D3D12_RESOURCE_STATES state = D3D12_RESOURCE_STATE_COMMON;
        if (type == D3D12_HEAP_TYPE_UPLOAD) state = D3D12_RESOURCE_STATE_GENERIC_READ;
        else if (type == D3D12_HEAP_TYPE_READBACK) state = D3D12_RESOURCE_STATE_COPY_DEST;
        else desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        // Previous submission completed before any resize. Release the old
        // allocation first to limit peak usage on memory-constrained hardware.
        capacity = 0;
        HRESULT hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE,
            &desc, state, nullptr, IID_PPV_ARGS(resource.ReleaseAndGetAddressOf()));
        if (SUCCEEDED(hr)) capacity = size;
        return hr;
    }
};

struct Executor {
    explicit Executor(ID3D12Device *host) : device(host) {}
    ~Executor() { if (event) CloseHandle(event); }
    std::mutex submission;
    bool disabled = false;
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
    ComPtr<ID3D12RootSignature> signature;
    ComPtr<ID3D12PipelineState> pipeline;
    ComPtr<ID3D12Fence> fence;
    HANDLE event = nullptr;
    UINT64 submitted = 0;
    Buffer upload, output, readback;
    std::shared_ptr<Executor> next_pending;

    HRESULT initialize() {
        D3D12_ROOT_PARAMETER params[2]{};
        params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV; // ByteAddressBuffer t0
        params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV; // RWByteAddressBuffer u0
        params[0].ShaderVisibility = params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
        D3D12_ROOT_SIGNATURE_DESC root{};
        root.NumParameters = 2;
        root.pParameters = params;
        ComPtr<ID3DBlob> blob;
        HRESULT hr = D3D12SerializeRootSignature(&root, D3D_ROOT_SIGNATURE_VERSION_1,
                                                blob.GetAddressOf(), nullptr);
        if (FAILED(hr)) return hr;
        hr = device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(),
                                         IID_PPV_ARGS(signature.GetAddressOf()));
        if (FAILED(hr)) return hr;
        D3D12_COMPUTE_PIPELINE_STATE_DESC compute{};
        compute.pRootSignature = signature.Get();
        compute.CS = {g_pica_shader, sizeof(g_pica_shader)};
        hr = device->CreateComputePipelineState(&compute, IID_PPV_ARGS(pipeline.GetAddressOf()));
        if (FAILED(hr)) return hr;
        D3D12_COMMAND_QUEUE_DESC desc{};
        desc.Type = D3D12_COMMAND_LIST_TYPE_COMPUTE;
        hr = device->CreateCommandQueue(&desc, IID_PPV_ARGS(queue.GetAddressOf()));
        if (FAILED(hr)) return hr;
        hr = device->CreateCommandAllocator(desc.Type, IID_PPV_ARGS(allocator.GetAddressOf()));
        if (FAILED(hr)) return hr;
        hr = device->CreateCommandList(0, desc.Type, allocator.Get(), pipeline.Get(),
                                       IID_PPV_ARGS(list.GetAddressOf()));
        if (FAILED(hr)) return hr;
        hr = list->Close();
        if (FAILED(hr)) return hr;
        hr = device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(fence.GetAddressOf()));
        if (FAILED(hr)) return hr;
        event = CreateEventExW(nullptr, nullptr, 0, EVENT_MODIFY_STATE | SYNCHRONIZE);
        return event ? S_OK : HRESULT_FROM_WIN32(GetLastError());
    }

    bool busy() const {
        return submitted && fence->GetCompletedValue() < submitted &&
               SUCCEEDED(device->GetDeviceRemovedReason());
    }

    HRESULT wait() {
        HRESULT hr = queue->Signal(fence.Get(), submitted);
        if (FAILED(hr)) return hr;
        if (fence->GetCompletedValue() < submitted) {
            hr = fence->SetEventOnCompletion(submitted, event);
            if (FAILED(hr)) return hr;
            DWORD result = WaitForSingleObjectEx(event, wait_limit_ms, FALSE);
            if (result == WAIT_FAILED) return HRESULT_FROM_WIN32(GetLastError());
            if (result != WAIT_OBJECT_0) return HRESULT_FROM_WIN32(ERROR_TIMEOUT);
        }
        // Device removal also signals the event and advances fences to UINT64_MAX.
        const UINT64 done = fence->GetCompletedValue();
        if (done == UINT64_MAX || done < submitted) return DXGI_ERROR_DEVICE_REMOVED;
        return device->GetDeviceRemovedReason();
    }

    HRESULT run(const void *packet, size_t packet_size, void *target, size_t target_size,
                unsigned x, unsigned y) {
        HRESULT hr = device->GetDeviceRemovedReason();
        if (FAILED(hr)) return hr;
        if (!pipeline) {
            hr = initialize();
            if (FAILED(hr)) return hr;
        }
        // One upload combines the immutable packet, read directly by the
        // shader on the Series S unified memory, and the initial render target.
        const UINT64 bytes = UINT64(packet_size) + target_size;
        hr = upload.ensure(device.Get(), bytes, D3D12_HEAP_TYPE_UPLOAD);
        if (FAILED(hr)) return hr;
        hr = output.ensure(device.Get(), target_size, D3D12_HEAP_TYPE_DEFAULT);
        if (FAILED(hr)) return hr;
        hr = readback.ensure(device.Get(), target_size, D3D12_HEAP_TYPE_READBACK);
        if (FAILED(hr)) return hr;
        void *mapped = nullptr;
        const D3D12_RANGE empty{0, 0};
        hr = upload.resource->Map(0, &empty, &mapped);
        if (FAILED(hr)) return hr;
        std::memcpy(mapped, packet, packet_size);
        std::memcpy(static_cast<unsigned char *>(mapped) + packet_size, target, target_size);
        const D3D12_RANGE written{0, static_cast<SIZE_T>(bytes)};
        upload.resource->Unmap(0, &written);

        hr = allocator->Reset();
        if (FAILED(hr)) return hr;
        hr = list->Reset(allocator.Get(), pipeline.Get());
        if (FAILED(hr)) return hr;
        // Buffers decay to COMMON when ExecuteCommandLists completes. The copy
        // implicitly promotes output from COMMON to COPY_DEST on each submission.
        list->CopyBufferRegion(output.resource.Get(), 0, upload.resource.Get(), packet_size, target_size);
        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition.pResource = output.resource.Get();
        barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
        barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
        list->ResourceBarrier(1, &barrier);
        list->SetComputeRootSignature(signature.Get());
        list->SetComputeRootShaderResourceView(0, upload.resource->GetGPUVirtualAddress());
        list->SetComputeRootUnorderedAccessView(1, output.resource->GetGPUVirtualAddress());
        list->Dispatch(x, y, 1);
        barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
        barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
        list->ResourceBarrier(1, &barrier);
        list->CopyBufferRegion(readback.resource.Get(), 0, output.resource.Get(), 0, target_size);
        hr = list->Close();
        if (FAILED(hr)) return hr;
        ID3D12CommandList *work[]{list.Get()};
        ++submitted;
        queue->ExecuteCommandLists(1, work);
        hr = wait();
        if (FAILED(hr)) return hr;
        const D3D12_RANGE completed{0, target_size};
        hr = readback.resource->Map(0, &completed, &mapped);
        if (FAILED(hr)) return hr;
        std::memcpy(target, mapped, target_size);
        readback.resource->Unmap(0, &empty);
        return S_OK;
    }
};

// The UI can detach/recreate a device while GX is submitting work. Only take
// the registry lock to exchange references, never during a dispatch or wait.
struct Registry {
    std::mutex lock;
    std::shared_ptr<Executor> attached, pending;
    void reap() {
        auto *slot = &pending;
        while (*slot) {
            auto &item = *slot;
            if (item->busy()) slot = &item->next_pending;
            else {
                auto next = std::move(item->next_pending);
                item = std::move(next);
            }
        }
    }
};
Registry &registry() {
    // A detached GX worker can outlive the host and C++ static destructors.
    static Registry *const state = new Registry;
    return *state;
}
}

extern "C" void msr_pica_set_device(void *device) {
    try {
        auto &state = registry();
        std::shared_ptr<Executor> replacement;
        if (device) replacement = std::make_shared<Executor>(static_cast<ID3D12Device *>(device));
        std::lock_guard<std::mutex> guard(state.lock);
        state.reap();
        state.attached.swap(replacement);
    } catch (...) { report("device attachment", E_OUTOFMEMORY); }
}

extern "C" int msr_pica_available(void) {
    try {
        auto &state = registry();
        std::lock_guard<std::mutex> guard(state.lock);
        if (state.pending) state.reap();
        return state.attached && SUCCEEDED(state.attached->device->GetDeviceRemovedReason());
    } catch (...) { return 0; }
}

extern "C" int msr_pica_dispatch(const void *input, size_t input_bytes, void *target,
                                 size_t target_bytes, unsigned groups_x, unsigned groups_y) {
    if (!input || !target || !input_bytes || !target_bytes ||
        input_bytes > UINT32_MAX || target_bytes > UINT32_MAX ||
        ((input_bytes | target_bytes) & 3u) || !groups_x || !groups_y ||
        groups_x > D3D12_CS_DISPATCH_MAX_THREAD_GROUPS_PER_DIMENSION ||
        groups_y > D3D12_CS_DISPATCH_MAX_THREAD_GROUPS_PER_DIMENSION) return 0;
    try {
        auto &state = registry();
        std::shared_ptr<Executor> engine;
        {
            std::lock_guard<std::mutex> guard(state.lock);
            engine = state.attached;
        }
        if (!engine) return 0;
        std::lock_guard<std::mutex> submit(engine->submission);
        if (engine->disabled) return 0;
        const HRESULT hr = engine->run(input, input_bytes, target, target_bytes, groups_x, groups_y);
        if (SUCCEEDED(hr)) return 1;
        report("compute submission", hr);
        engine->disabled = true;
        std::lock_guard<std::mutex> guard(state.lock);
        if (state.attached == engine) state.attached.reset();
        // A timeout is not proof of device removal. Pin all referenced heaps
        // and the fence event until completion, while CPU replay remains safe.
        if (engine->busy()) {
            engine->next_pending = std::move(state.pending);
            state.pending = engine;
        }
    } catch (...) { report("compute dispatch", E_FAIL); }
    return 0;
}
