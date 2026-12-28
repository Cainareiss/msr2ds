// SPDX-License-Identifier: GPL-3.0-or-later
// UWP D3D12 host. Runtime startup is enabled when a UWP runtime library is supplied.
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_3.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.ApplicationModel.h>
#include <winrt/Windows.ApplicationModel.Core.h>
#include <winrt/Windows.Graphics.Display.h>
#include <winrt/Windows.Gaming.Input.h>
#include <winrt/Windows.UI.Core.h>
#include "frame_bridge.h"
#ifdef MSR_UWP_RUNTIME_LINKED
#include "runtime_session.h"
#include <winrt/Windows.Storage.h>
#endif
#include <algorithm>
#include <cstring>
#include <vector>

using namespace winrt;
using namespace Windows::ApplicationModel::Core;
using namespace Windows::UI::Core;
using namespace Windows::Graphics::Display;
using namespace Windows::Gaming::Input;
namespace platform = msr::uwp;

class Host : public implements<Host, IFrameworkView> {
#ifdef MSR_UWP_RUNTIME_LINKED
    RuntimeSession runtime;
#endif
    CoreWindow window{nullptr};
    com_ptr<ID3D12Device> device;
    com_ptr<ID3D12CommandQueue> queue;
    com_ptr<ID3D12CommandAllocator> allocator;
    com_ptr<ID3D12GraphicsCommandList> commands;
    com_ptr<ID3D12Fence> fence;
    com_ptr<IDXGISwapChain3> swap;
    com_ptr<ID3D12Resource> back[2], upload;
    handle fence_event;
    UINT64 fence_value = 0;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
    unsigned width = 0, height = 0;
    bool visible = true, closed = false, resize = true, active = false;
    std::vector<std::uint8_t> pixels;

    void wait_gpu() {
        if (!queue || !fence) return;
        const UINT64 value = ++fence_value;
        check_hresult(queue->Signal(fence.get(), value));
        if (fence->GetCompletedValue() < value) {
            check_hresult(fence->SetEventOnCompletion(value, fence_event.get()));
            if (WaitForSingleObjectEx(fence_event.get(), INFINITE, FALSE) != WAIT_OBJECT_0)
                throw_last_error();
        }
    }
    void create_device() {
        check_hresult(D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_12_0,
            guid_of<ID3D12Device>(), device.put_void()));
        D3D12_COMMAND_QUEUE_DESC q{};
        q.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
        check_hresult(device->CreateCommandQueue(&q, guid_of<ID3D12CommandQueue>(), queue.put_void()));
        check_hresult(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,
            guid_of<ID3D12CommandAllocator>(), allocator.put_void()));
        check_hresult(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.get(),
            nullptr, guid_of<ID3D12GraphicsCommandList>(), commands.put_void()));
        check_hresult(commands->Close());
        check_hresult(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, guid_of<ID3D12Fence>(), fence.put_void()));
        fence_event.attach(CreateEventExW(nullptr, nullptr, 0, EVENT_ALL_ACCESS));
        if (!fence_event) throw_last_error();
    }
    void buffers() {
        auto b = window.Bounds();
        const double scale = DisplayInformation::GetForCurrentView().LogicalDpi() / 96.0;
        unsigned w = std::max(1u, static_cast<unsigned>(b.Width * scale));
        unsigned h = std::max(1u, static_cast<unsigned>(b.Height * scale));
        if (swap && width == w && height == h && back[0]) { resize = false; return; }
        if (!device) create_device();
        wait_gpu();
        back[0] = nullptr; back[1] = nullptr; upload = nullptr;
        if (swap) {
            check_hresult(swap->ResizeBuffers(2, w, h, DXGI_FORMAT_B8G8R8A8_UNORM, 0));
        } else {
            com_ptr<IDXGIFactory4> factory;
            check_hresult(CreateDXGIFactory2(0, guid_of<IDXGIFactory4>(), factory.put_void()));
            DXGI_SWAP_CHAIN_DESC1 desc{};
            desc.Width = w; desc.Height = h; desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
            desc.SampleDesc.Count = 1; desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
            desc.BufferCount = 2; desc.Scaling = DXGI_SCALING_STRETCH;
            desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
            auto core = window.as<::IUnknown>();
            com_ptr<IDXGISwapChain1> chain;
            check_hresult(factory->CreateSwapChainForCoreWindow(queue.get(), core.get(), &desc, nullptr, chain.put()));
            swap = chain.as<IDXGISwapChain3>();
        }
        for (UINT i = 0; i < 2; ++i)
            check_hresult(swap->GetBuffer(i, guid_of<ID3D12Resource>(), back[i].put_void()));
        auto td = back[0]->GetDesc();
        UINT64 bytes = 0;
        device->GetCopyableFootprints(&td, 0, 1, 0, &footprint, nullptr, nullptr, &bytes);
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_UPLOAD;
        heap.CreationNodeMask = 1; heap.VisibleNodeMask = 1;
        D3D12_RESOURCE_DESC buf{};
        buf.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        buf.Width = bytes; buf.Height = 1; buf.DepthOrArraySize = 1; buf.MipLevels = 1;
        buf.SampleDesc.Count = 1; buf.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        check_hresult(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &buf,
            D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, guid_of<ID3D12Resource>(), upload.put_void()));
        width = static_cast<unsigned>(td.Width); height = td.Height;
        pixels.resize(std::size_t(width) * height * 4);
        resize = false;
    }
    void present_pixels() {
        // A single allocator and upload buffer are reused only after the GPU completes.
        void* mapped = nullptr;
        D3D12_RANGE no_read{0, 0};
        check_hresult(upload->Map(0, &no_read, &mapped));
        auto* dst = static_cast<std::uint8_t*>(mapped) + footprint.Offset;
        for (unsigned y = 0; y < height; ++y)
            memcpy(dst + std::size_t(y) * footprint.Footprint.RowPitch,
                   pixels.data() + std::size_t(y) * width * 4, std::size_t(width) * 4);
        upload->Unmap(0, nullptr);
        check_hresult(allocator->Reset());
        check_hresult(commands->Reset(allocator.get(), nullptr));
        auto* target = back[swap->GetCurrentBackBufferIndex()].get();
        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition.pResource = target;
        barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_PRESENT;
        barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_DEST;
        commands->ResourceBarrier(1, &barrier);
        D3D12_TEXTURE_COPY_LOCATION src{}, dest{};
        src.pResource = upload.get(); src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        src.PlacedFootprint = footprint;
        dest.pResource = target; dest.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        commands->CopyTextureRegion(&dest, 0, 0, 0, &src, nullptr);
        std::swap(barrier.Transition.StateBefore, barrier.Transition.StateAfter);
        commands->ResourceBarrier(1, &barrier);
        check_hresult(commands->Close());
        ID3D12CommandList* list[] = {commands.get()};
        queue->ExecuteCommandLists(1, list);
        const HRESULT hr = swap->Present(1, 0);
        if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) {
            back[0] = nullptr; back[1] = nullptr; upload = nullptr; swap = nullptr;
            commands = nullptr; allocator = nullptr; fence = nullptr; queue = nullptr; device = nullptr;
            fence_event.close(); fence_value = 0; resize = true;
            return;
        }
        check_hresult(hr);
        wait_gpu();
    }

    void poll() {
        platform::PadState p{};
        auto pads = Gamepad::Gamepads();
        if (pads.Size()) {
            auto r = pads.GetAt(0).GetCurrentReading();
            auto has = [&](GamepadButtons b) { return (r.Buttons & b) == b; };
            if (has(GamepadButtons::A)) p.buttons |= platform::South;
            if (has(GamepadButtons::B)) p.buttons |= platform::East;
            if (has(GamepadButtons::X)) p.buttons |= platform::West;
            if (has(GamepadButtons::Y)) p.buttons |= platform::North;
            if (has(GamepadButtons::LeftShoulder)) p.buttons |= platform::LB;
            if (has(GamepadButtons::RightShoulder)) p.buttons |= platform::RB;
            if (r.LeftTrigger > 0.5) p.buttons |= platform::LT;
            if (r.RightTrigger > 0.5) p.buttons |= platform::RT;
            if (has(GamepadButtons::Menu)) p.buttons |= platform::Menu;
            if (has(GamepadButtons::View)) p.buttons |= platform::View;
            if (has(GamepadButtons::DPadUp)) p.buttons |= platform::DUp;
            if (has(GamepadButtons::DPadDown)) p.buttons |= platform::DDown;
            if (has(GamepadButtons::DPadLeft)) p.buttons |= platform::DLeft;
            if (has(GamepadButtons::DPadRight)) p.buttons |= platform::DRight;
            p.lx = r.LeftThumbstickX; p.ly = r.LeftThumbstickY;
            p.rx = r.RightThumbstickX; p.ry = r.RightThumbstickY;
        }
        // The runtime applies menu mapping when consuming this snapshot.
        platform::set_pad(platform::map_pad(p, false));
    }

    void draw() {
        if (resize || !swap) buffers();
        poll();
        auto f = platform::latest_frame();
        const auto buttons = platform::latest_pad().buttons;
        constexpr std::uint8_t colors[8][3] = {
            {255,255,255},{255,255,0},{0,255,255},{0,255,0},
            {255,0,255},{255,0,0},{0,0,255},{32,32,32}
        };
        for (unsigned y = 0; y < height; ++y) for (unsigned x = 0; x < width; ++x) {
            auto* d = pixels.data() + (std::size_t(y) * width + x) * 4;
            // Fit the 3DS image to the display with black borders.
            unsigned vw = f.width ? std::min(width, unsigned(std::uint64_t(height) * f.width / 240)) : width;
            unsigned vh = f.width ? std::min(height, unsigned(std::uint64_t(width) * 240 / f.width)) : height;
            vw = std::max(1u, vw); vh = std::max(1u, vh);
            unsigned ox = (width - vw) / 2, oy = (height - vh) / 2;
            if (f.width && f.rgba.size() == std::size_t(f.width) * 240 * 4) {
                if (x >= ox && x < ox + vw && y >= oy && y < oy + vh) {
                    auto* s = f.rgba.data() + (std::size_t(y - oy) * 240 / vh * f.width + std::size_t(x - ox) * f.width / vw) * 4;
                    d[0] = s[2]; d[1] = s[1]; d[2] = s[0];
                } else d[0] = d[1] = d[2] = 0;
            } else {
                auto& c = colors[std::min(7u, unsigned(std::uint64_t(x) * 8 / width))];
                d[0] = c[2]; d[1] = c[1]; d[2] = c[0];
                if (buttons && y > height * 9 / 10) d[0] = d[1] = d[2] = 255;
#ifdef MSR_UWP_RUNTIME_LINKED
                if (runtime.status() < 0 && y > height * 9 / 10) { d[0] = 0; d[1] = 0; d[2] = 255; }
#endif
            }
            d[3] = 255;
        }
        present_pixels();
    }
public:
    void Initialize(CoreApplicationView const& view) {
        view.Activated([this](auto const&, auto const&) { active = true; if (window) window.Activate(); });
        CoreApplication::Suspending([this](auto const&, auto const& args) {
            platform::set_pad({});
            wait_gpu();
        });
    }
    void SetWindow(CoreWindow const& w) {
        window = w;
        w.SizeChanged([this](auto const&, auto const&) { resize = true; });
        w.VisibilityChanged([this](auto const&, auto const& a) { visible = a.Visible(); if (!visible) platform::set_pad({}); });
        w.Closed([this](auto const&, auto const&) {
            closed = true;
#ifdef MSR_UWP_RUNTIME_LINKED
            runtime.stop();
#endif
        });
        DisplayInformation::GetForCurrentView().DpiChanged([this](auto const&, auto const&) { resize = true; });
    }
    void Load(hstring const&) {
#ifdef MSR_UWP_RUNTIME_LINKED
        const auto folder = winrt::Windows::Storage::ApplicationData::Current().LocalFolder().Path();
        runtime.start(winrt::to_string(folder));
#endif
    }
    void Run() {
        while (!closed) {
            if (visible && active) {
                window.Dispatcher().ProcessEvents(CoreProcessEventsOption::ProcessAllIfPresent);
                if (!closed && visible) draw();
            } else window.Dispatcher().ProcessEvents(CoreProcessEventsOption::ProcessOneAndAllPending);
        }
    }
    void Uninitialize() {
        platform::set_pad({});
#ifdef MSR_UWP_RUNTIME_LINKED
        runtime.stop();
#endif
    }
};
class App : public implements<App, IFrameworkViewSource> {
public:
    IFrameworkView CreateView() { return make<Host>(); }
};
int __stdcall wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    init_apartment(apartment_type::multi_threaded);
    CoreApplication::Run(make<App>());
}
