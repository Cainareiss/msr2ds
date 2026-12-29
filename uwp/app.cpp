// SPDX-License-Identifier: GPL-3.0-or-later
// UWP D3D12 host. Runtime startup is enabled when a UWP runtime library is supplied.
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <wincodec.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.ApplicationModel.h>
#include <winrt/Windows.ApplicationModel.Activation.h>
#include <winrt/Windows.ApplicationModel.Core.h>
#include <winrt/Windows.Graphics.Display.h>
#include <winrt/Windows.Gaming.Input.h>
#include <winrt/Windows.UI.Core.h>
#include "frame_bridge.h"
#include "frontend.h"
#include <winrt/Windows.Storage.h>
#ifdef MSR_PICA_DX12
#include "pica_device.h"
#endif
#ifdef MSR_UWP_RUNTIME_LINKED
#include "runtime_session.h"
#include <filesystem>
#include <thread>
#endif
#include <algorithm>
#include <cstring>
#include <limits>
#include <vector>
#include <utility>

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
    CoreDispatcher dispatcher{nullptr};
    CoreApplicationView::Activated_revoker activated_event;
    CoreApplication::Suspending_revoker suspending_event;
    CoreApplication::Resuming_revoker resuming_event;
    CoreWindow::SizeChanged_revoker size_event;
    CoreWindow::VisibilityChanged_revoker visibility_event;
    CoreWindow::Activated_revoker focus_event;
    CoreWindow::Closed_revoker closed_event;
    DisplayInformation::DpiChanged_revoker dpi_event;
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
    bool focused = true, suspended = false, gamepad_connected = false;
    std::vector<std::uint8_t> pixels;
    platform::FrontendBackdrop backdrop;
    platform::FrontendState frontend_state{};
    bool frontend_valid = false;
    bool game_data_missing = false;
    unsigned frontend_width = 0, frontend_height = 0;

    void load_backdrop() {
        // WIC decodes once on the CPU. Presentation remains exclusively D3D12.
        com_ptr<IWICImagingFactory2> imaging;
        check_hresult(CoCreateInstance(CLSID_WICImagingFactory2, nullptr, CLSCTX_INPROC_SERVER,
            guid_of<IWICImagingFactory2>(), imaging.put_void()));
        const auto folder = Windows::ApplicationModel::Package::Current().InstalledLocation().Path();
        const auto path = folder + L"\\Assets\\mission.png";
        com_ptr<IWICBitmapDecoder> decoder;
        check_hresult(imaging->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ,
            WICDecodeMetadataCacheOnLoad, decoder.put()));
        com_ptr<IWICBitmapFrameDecode> frame;
        check_hresult(decoder->GetFrame(0, frame.put()));
        UINT w = 0, h = 0;
        check_hresult(frame->GetSize(&w, &h));
        if (!w || !h || w > 8192 || h > 8192) throw_hresult(E_INVALIDARG);
        com_ptr<IWICFormatConverter> converter;
        check_hresult(imaging->CreateFormatConverter(converter.put()));
        check_hresult(converter->Initialize(frame.get(), GUID_WICPixelFormat32bppBGRA,
            WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom));
        platform::FrontendBackdrop decoded{w, h, {}};
        decoded.bgra.resize(std::size_t(w) * h * 4);
        check_hresult(converter->CopyPixels(nullptr, w * 4,
            static_cast<UINT>(decoded.bgra.size()), decoded.bgra.data()));
        backdrop = std::move(decoded);
        frontend_valid = false;
    }

#ifdef MSR_UWP_RUNTIME_LINKED
    void prepare_runtime(hstring local, hstring installed) {
        auto weak = get_weak();
        // File-system metadata checks stay off the UI thread. The worker only
        // captures paths and a weak host; starting the session stays on the UI.
        std::thread([weak, local, installed] {
            bool missing = true;
            try {
                std::error_code game_error, module_error;
                const auto game = std::filesystem::path(local.c_str()) / L"game.cci";
                const auto module = std::filesystem::path(installed.c_str()) / L"msr_aot.dll";
                const bool have_game = std::filesystem::is_regular_file(game, game_error);
                const bool have_module = std::filesystem::is_regular_file(module, module_error);
                missing = !have_game || !have_module || game_error || module_error;
            } catch (...) {
                OutputDebugStringW(L"MSR UWP: could not inspect game data paths.\n");
            }
            try {
                struct Apartment {
                    Apartment() { winrt::init_apartment(apartment_type::multi_threaded); }
                    ~Apartment() { winrt::uninit_apartment(); }
                } apartment;
                if (auto self = weak.get()) {
                    self->dispatcher.RunAsync(CoreDispatcherPriority::Normal, [weak, local, missing] {
                        if (auto host = weak.get()) {
                            if (host->closed) return;
                            host->game_data_missing = missing;
                            host->frontend_valid = false;
                            if (missing) {
                                OutputDebugStringW(L"MSR UWP: game.cci or packaged msr_aot.dll is missing; runtime not started.\n");
                                return;
                            }
#ifdef MSR_PICA_DX12
                            // The file check can finish before the first draw.
                            // Let GX use the host device from its first batch.
                            if (!host->device) {
                                try { host->create_device(); }
                                catch (hresult_error const& error) {
                                    host->release_device();
                                    OutputDebugStringW(error.message().c_str());
                                    // The normal draw loop retries device creation.
                                }
                            }
#endif
                            host->runtime.start(winrt::to_string(local));
                        }
                    });
                }
            } catch (hresult_error const&) {
                // The dispatcher can close while the file check is finishing.
            }
        }).detach();
    }
#endif

    void check_device() {
        check_hresult(device->GetDeviceRemovedReason());
        if (fence->GetCompletedValue() == std::numeric_limits<UINT64>::max())
            throw_hresult(DXGI_ERROR_DEVICE_REMOVED);
    }
    void release_device() noexcept {
#ifdef MSR_PICA_DX12
        // In-flight compute holds its own references through fence completion.
        msr_pica_set_device(nullptr);
#endif
        back[0] = nullptr; back[1] = nullptr; upload = nullptr; swap = nullptr;
        commands = nullptr; allocator = nullptr; fence = nullptr;
        queue = nullptr; device = nullptr;
        fence_event.close(); fence_value = 0; resize = true;
    }
    void wait_gpu() {
        if (!queue || !fence) return;
        check_device();
        const UINT64 value = ++fence_value;
        check_hresult(queue->Signal(fence.get(), value));
        if (fence->GetCompletedValue() < value) {
            check_hresult(fence->SetEventOnCompletion(value, fence_event.get()));
            const DWORD result = WaitForSingleObjectEx(fence_event.get(), 5000, FALSE);
            if (result == WAIT_FAILED) throw_last_error();
            if (result != WAIT_OBJECT_0) {
                check_device();
                throw_hresult(HRESULT_FROM_WIN32(ERROR_TIMEOUT));
            }
        }
        check_device();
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
#ifdef MSR_PICA_DX12
        msr_pica_set_device(device.get());
#endif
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
        check_hresult(swap->Present(1, 0));
        wait_gpu();
    }

    void poll() {
        platform::PadState p{};
        auto pads = Gamepad::Gamepads();
        gamepad_connected = pads.Size() != 0;
        if (gamepad_connected && focused) {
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
#ifdef MSR_UWP_RUNTIME_LINKED
        const int runtime_status = runtime.status();
#endif
        const bool has_frame = f.width && f.rgba.size() == std::size_t(f.width) * 240 * 4;
        if (!has_frame) {
            platform::FrontendState state{};
            state.gamepad_connected = gamepad_connected;
            state.buttons = buttons;
#ifdef MSR_UWP_RUNTIME_LINKED
            state.runtime_linked = true;
            state.runtime_status = runtime_status;
            state.game_data_missing = game_data_missing;
#endif
            if (!frontend_valid || frontend_width != width || frontend_height != height ||
                frontend_state.runtime_linked != state.runtime_linked ||
                frontend_state.runtime_status != state.runtime_status ||
                frontend_state.game_data_missing != state.game_data_missing ||
                frontend_state.gamepad_connected != state.gamepad_connected ||
                frontend_state.buttons != state.buttons) {
                platform::render_frontend(width, height, pixels, state, &backdrop);
                frontend_state = state;
                frontend_width = width; frontend_height = height;
                frontend_valid = true;
            }
        } else {
            frontend_valid = false;
            // Compute the fitted rectangle once per frame, then convert RGBA to BGRA.
            const unsigned vw = std::max(1u, std::min(width,
                unsigned(std::uint64_t(height) * f.width / 240)));
            const unsigned vh = std::max(1u, std::min(height,
                unsigned(std::uint64_t(width) * 240 / f.width)));
            const unsigned ox = (width - vw) / 2, oy = (height - vh) / 2;
            for (unsigned y = 0; y < height; ++y) for (unsigned x = 0; x < width; ++x) {
                auto* d = pixels.data() + (std::size_t(y) * width + x) * 4;
                if (x >= ox && x < ox + vw && y >= oy && y < oy + vh) {
                    auto* source = f.rgba.data() + (std::size_t(y - oy) * 240 / vh * f.width +
                        std::size_t(x - ox) * f.width / vw) * 4;
                    d[0] = source[2]; d[1] = source[1]; d[2] = source[0];
                } else d[0] = d[1] = d[2] = 0;
#ifdef MSR_UWP_RUNTIME_LINKED
                if (runtime_status < 0 && y >= height - std::min(height, 8u)) {
                    d[0] = 0; d[1] = 0; d[2] = 255;
                }
#endif
                d[3] = 255;
            }
        }
        present_pixels();
    }
public:
    void Initialize(CoreApplicationView const& view) {
        auto weak = get_weak();
        activated_event = view.Activated(auto_revoke, [weak](auto const&, auto const&) {
            if (auto self = weak.get()) {
                self->active = true;
                if (self->window) self->window.Activate();
            }
        });
        suspending_event = CoreApplication::Suspending(auto_revoke, [weak](auto const&, auto const&) {
            if (auto self = weak.get()) {
                self->suspended = true;
                platform::set_pad({});
                // Keep GPU resources alive. Suspension must not block the UI on a fence.
            }
        });
        resuming_event = CoreApplication::Resuming(auto_revoke, [weak](auto const&, auto const&) {
            if (auto self = weak.get()) {
                // Resuming can arrive off the UI thread; marshal all host state changes.
                if (self->dispatcher) self->dispatcher.RunAsync(CoreDispatcherPriority::Normal, [weak] {
                    if (auto host = weak.get()) {
                        host->suspended = false;
                        host->resize = true;
                    }
                });
            }
        });
    }
    void SetWindow(CoreWindow const& w) {
        window = w;
        dispatcher = w.Dispatcher();
        visible = w.Visible();
        auto weak = get_weak();
        size_event = w.SizeChanged(auto_revoke, [weak](auto const&, auto const&) {
            if (auto self = weak.get()) self->resize = true;
        });
        visibility_event = w.VisibilityChanged(auto_revoke, [weak](auto const&, auto const& a) {
            if (auto self = weak.get()) {
                self->visible = a.Visible();
                if (!self->visible) platform::set_pad({});
            }
        });
        focus_event = w.Activated(auto_revoke, [weak](auto const&, auto const& a) {
            if (auto self = weak.get()) {
                self->focused = a.WindowActivationState() != CoreWindowActivationState::Deactivated;
                if (!self->focused) platform::set_pad({});
            }
        });
        closed_event = w.Closed(auto_revoke, [weak](auto const&, auto const&) {
            if (auto self = weak.get()) {
                self->closed = true;
                platform::set_pad({});
#ifdef MSR_UWP_RUNTIME_LINKED
                self->runtime.stop();
#endif
            }
        });
        dpi_event = DisplayInformation::GetForCurrentView().DpiChanged(auto_revoke,
            [weak](auto const&, auto const&) {
                if (auto self = weak.get()) self->resize = true;
            });
    }
    void Load(hstring const&) {
        try { load_backdrop(); }
        catch (hresult_error const& error) {
            OutputDebugStringW(L"MSR UWP: could not load mission artwork.\n");
            OutputDebugStringW(error.message().c_str());
        }
#ifdef MSR_UWP_RUNTIME_LINKED
        const auto folder = winrt::Windows::Storage::ApplicationData::Current().LocalFolder().Path();
        const auto installed = Windows::ApplicationModel::Package::Current().InstalledLocation().Path();
        try { prepare_runtime(folder, installed); }
        catch (std::exception const&) {
            game_data_missing = true;
            OutputDebugStringW(L"MSR UWP: could not start game data inspection; runtime not started.\n");
        }
#endif
    }
    void Run() {
        while (!closed) {
            if (visible && active && !suspended) {
                dispatcher.ProcessEvents(CoreProcessEventsOption::ProcessAllIfPresent);
                if (!closed && visible && !suspended) {
                    try { draw(); }
                    catch (hresult_error const& error) {
                        // Removal can also surface in resize, Map, Reset, or a fence wait.
                        const HRESULT hr = error.code();
                        if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET ||
                            (device && FAILED(device->GetDeviceRemovedReason()))) {
                            release_device();
                        } else throw;
                    }
                }
            } else dispatcher.ProcessEvents(CoreProcessEventsOption::ProcessOneAndAllPending);
        }
    }
    void Uninitialize() {
        closed = true;
        activated_event.revoke(); suspending_event.revoke(); resuming_event.revoke();
        size_event.revoke(); visibility_event.revoke(); focus_event.revoke();
        closed_event.revoke(); dpi_event.revoke();
        platform::set_pad({});
#ifdef MSR_UWP_RUNTIME_LINKED
        runtime.stop();
#endif
        try { wait_gpu(); } catch (hresult_error const&) {
            OutputDebugStringW(L"MSR UWP: GPU did not drain during shutdown.\n");
        }
        release_device();
    }
};
class App : public implements<App, IFrameworkViewSource> {
public:
    IFrameworkView CreateView() { return make<Host>(); }
};
int __stdcall wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    try {
        init_apartment(apartment_type::multi_threaded);
        CoreApplication::Run(make<App>());
        return 0;
    } catch (hresult_error const& error) {
        OutputDebugStringW(error.message().c_str());
        return static_cast<int>(error.code());
    }
}
