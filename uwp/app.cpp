// SPDX-License-Identifier: GPL-3.0-or-later
// UWP D3D12 host. Runtime startup is enabled when a UWP runtime library is supplied.
#include <windows.h>
#include <fileapifromapp.h>
#include <winrt/Windows.System.h>
#include "launcher.h"
#include "boot_log.h"
#include "dx12_requirements.h"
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
#include <winrt/Windows.Storage.Search.h>
#ifdef MSR_PICA_DX12
#include "pica_device.h"
#endif
#ifdef MSR_UWP_RUNTIME_LINKED
#include "runtime_session.h"
#endif
#include <filesystem>
#include <fstream>
#include <string_view>
#include <thread>
#include <algorithm>
#include <cstring>
#include <limits>
#include <vector>
#include <utility>
#include <cmath>
#include <exception>

using namespace winrt;
using namespace Windows::ApplicationModel::Core;
using namespace Windows::UI::Core;
using namespace Windows::Graphics::Display;
using namespace Windows::Gaming::Input;
namespace platform = msr::uwp;
namespace boot = platform::boot_log;

namespace {
using namespace Windows::Storage;
namespace fs = std::filesystem;

struct Apartment {
    Apartment() { winrt::init_apartment(apartment_type::multi_threaded); }
    ~Apartment() { winrt::uninit_apartment(); }
};

fs::path settings_path() {
    return fs::path(ApplicationData::Current().LocalFolder().Path().c_str()) / L"launcher.ini";
}

bool save_options(const platform::LauncherView& view) {
    // Keep these UI preferences separate from the runtime's user/msr/settings.ini.
    try {
        const auto path = settings_path();
        auto temp = path;
        temp += L".partial";
        std::ofstream out(temp, std::ios::trunc);
        out << view.fps << ' ' << view.output_height << ' ' << view.mods_enabled << '\n';
        out.close();
        if (!out) return false;
        if (ReplaceFileFromAppW(path.c_str(), temp.c_str(), nullptr, 0, nullptr, nullptr)) return true;
        return GetLastError() == ERROR_FILE_NOT_FOUND && MoveFileFromAppW(temp.c_str(), path.c_str());
    } catch (...) { return false; }
}

std::wstring lowercase(const hstring& name) {
    std::wstring s(name.c_str(), name.size());
    for (auto& c : s) if (c >= L'A' && c <= L'Z') c += L'a' - L'A';
    return s;
}

bool safe_item(const IStorageItem& item) {
    const std::wstring name = lowercase(item.Name());
    return !name.empty() && name.front() != L'.' && name.back() != L'.' && name.back() != L' ' &&
        name.find_first_of(L"\\/:*?\"<>|") == std::wstring::npos &&
        !(static_cast<unsigned>(item.Attributes()) & FILE_ATTRIBUTE_REPARSE_POINT);
}

bool allowed_data(const std::wstring& name, bool textures, unsigned depth) {
    const auto dot = name.rfind(L'.');
    if (dot == std::wstring::npos) return false;
    const auto ext = std::wstring_view(name).substr(dot);
    if (textures) return name == L"pack.json" || (ext == L".png" && name.starts_with(L"tex1_"));
    if (depth == 0) return name == L"code.ips" || name == L"code.bps";
    // Never import host libraries, executable files, scripts or guest binaries
    // outside the permitted RomFS folders. File associations also filter USB.
    static constexpr std::wstring_view types[] = {
        L".ips", L".bps", L".stub", L".bin", L".pkg", L".bctex",
        L".bfont", L".buct", L".bcwav", L".bcstm", L".bclyt", L".bclim",
        L".bcmdl", L".bcsar", L".bmsad", L".bmsld", L".bmslink", L".bmssd",
        L".bmssv", L".bmscc", L".bmscu", L".bmsnav", L".bmses", L".bmsat",
        L".bmsmd", L".bmsbk", L".bmscp", L".bmsrs", L".bmsms", L".xml",
        L".json", L".png", L".ogg", L".wav", L".flac", L".mp3"
    };
    return std::find(std::begin(types), std::end(types), ext) != std::end(types);
}

unsigned copy_tree(const StorageFolder& src, const StorageFolder& dst, bool textures, unsigned depth) {
    if (depth > 32) throw_hresult(E_INVALIDARG);
    unsigned files = 0;
    for (uint32_t first = 0;;) {
        const auto items = src.GetItemsAsync(first, 64).get();
        if (!items.Size()) break;
        for (const auto& item : items) {
            if (!safe_item(item)) continue;
            const hstring name = item.Name();
            const auto lower = lowercase(name);
            if (item.IsOfType(StorageItemTypes::Folder)) {
                if (!textures && depth == 0 && lower != L"romfs" && lower != L"romfs_ext") continue;
                auto child = dst.CreateFolderAsync(name, CreationCollisionOption::FailIfExists).get();
                files += copy_tree(item.as<StorageFolder>(), child, textures, depth + 1);
            } else if (item.IsOfType(StorageItemTypes::File) && allowed_data(lower, textures, depth)) {
                item.as<StorageFile>().CopyAsync(dst, name, NameCollisionOption::FailIfExists).get();
                if (lower != L"pack.json") ++files;
            }
        }
        first += items.Size();
    }
    return files;
}

StorageFolder subfolder(const StorageFolder& parent, const wchar_t* name) {
    auto item = parent.TryGetItemAsync(name).get();
    if (!item || !safe_item(item) || !item.IsOfType(StorageItemTypes::Folder)) return nullptr;
    return item.as<StorageFolder>();
}

// Run only on an MTA worker. A pack becomes visible to the runtime in one move
// after its last file arrives. Never replace a user's existing pack.
std::string import_usb() {
    const auto local = ApplicationData::Current().LocalFolder();
    const auto open = CreationCollisionOption::OpenIfExists;
    auto user = local.CreateFolderAsync(L"user", open).get();
    auto mods = user.CreateFolderAsync(L"mods", open).get();
    unsigned added = 0, duplicate = 0, packs = 0;
    const auto drives = KnownFolders::RemovableDevices().GetFoldersAsync().get();
    if (!drives.Size()) return "CONECTE O USB E TENTE NOVAMENTE";
    for (const auto& drive : drives) {
        auto root = subfolder(drive, L"MSR");
        if (!root) continue;
        for (bool textures : {false, true}) {
            auto src = subfolder(root, textures ? L"textures" : L"mods");
            if (!src) continue;
            auto dst = mods.CreateFolderAsync(textures ? L"textures" : L"game", open).get();
            const auto folders = src.GetFoldersAsync().get();
            for (const auto& folder : folders) {
                if (!safe_item(folder)) continue;
                const auto name = folder.Name();
                if (dst.TryGetItemAsync(name).get()) { ++duplicate; continue; }
                auto stage = local.CreateFolderAsync(L".msr-import", CreationCollisionOption::GenerateUniqueName).get();
                try {
                    if (!copy_tree(folder, stage, textures, 0)) {
                        stage.DeleteAsync(StorageDeleteOption::PermanentDelete).get();
                        continue;
                    }
                    const auto final = fs::path(dst.Path().c_str()) / name.c_str();
                    if (!MoveFileFromAppW(stage.Path().c_str(), final.c_str())) throw_last_error();
                    if (textures) ++packs;
                    else ++added;
                } catch (...) {
                    try { stage.DeleteAsync(StorageDeleteOption::PermanentDelete).get(); } catch (...) {}
                    throw;
                }
            }
        }
    }
    if (added || packs) {
        std::string report = std::to_string(added) + " MODS / " + std::to_string(packs) + " PACOTES SALVOS";
        if (duplicate) report += " / " + std::to_string(duplicate) + " REPETIDOS";
        return report;
    }
    return duplicate ? "PACOTES JA INSTALADOS" : "NENHUM PACOTE EM MSR/MODS OU MSR/TEXTURES";
}
}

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
    CoreWindow::KeyDown_revoker key_event;
    SystemNavigationManager::BackRequested_revoker back_event;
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
    double logical_dpi = 96.0;
    bool first_frame_logged = false;
    bool visible = true, closed = false, resize = true, active = false;
    bool focused = true, suspended = false, gamepad_connected = false;
    std::vector<std::uint8_t> pixels;
    platform::FrontendBackdrop backdrop;
    platform::FrontendState frontend_state{};
    bool frontend_valid = false;
    platform::Launcher launcher;
    std::string local_path, game_path;
    std::uint32_t previous_buttons = 0;
    bool suppress_gamepad = false;
    unsigned frontend_width = 0, frontend_height = 0;

    void update_dpi() noexcept {
        try {
            const double value = DisplayInformation::GetForCurrentView().LogicalDpi();
            logical_dpi = std::isfinite(value) && value > 0.0 && value <= 1000.0 ? value : 96.0;
        } catch (hresult_error const& error) {
            boot::hresult("DisplayInformation.LogicalDpi; using 96 DPI", error.code());
            logical_dpi = 96.0;
        } catch (...) {
            boot::write("DisplayInformation.LogicalDpi failed; using 96 DPI");
            logical_dpi = 96.0;
        }
    }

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

    void prepare_runtime() {
        boot::write("prepare_runtime: checking packaged data");
        // Inspect data without launching the runtime. Only the Start action
        // may consume the process-wide single-session latch.
        auto weak = get_weak();
        launcher.view.busy = true;
        std::thread([weak] {
            try {
                Apartment apartment;
                const auto local = Windows::Storage::ApplicationData::Current().LocalFolder().Path();
                const auto installed = Windows::ApplicationModel::Package::Current().InstalledLocation().Path();
                const auto package = fs::path(installed.c_str());
                auto game = package / L"game.cci";
                std::error_code ec;
                if (!fs::is_regular_file(game, ec)) game = fs::path(local.c_str()) / L"game.cci";
                const bool has_game = fs::is_regular_file(game, ec);
                const bool has_module = fs::is_regular_file(package / L"msr_aot.dll", ec);
                boot::number("packaged AOT present", has_module);
                boot::number("game data present", has_game);
                unsigned fps = 60, height = 0;
                bool mods = true;
                std::ifstream in(settings_path());
                if (!(in >> fps >> height >> mods)) { fps = 60; height = 0; mods = true; }
                if (auto self = weak.get()) {
                    self->dispatcher.RunAsync(CoreDispatcherPriority::Normal, [weak, local, game, has_game, has_module, fps, height, mods] {
                        if (auto host = weak.get()) {
                            if (host->closed) return;
                            host->local_path = winrt::to_string(local);
                            host->game_path = winrt::to_string(hstring(game.c_str()));
                            host->launcher.set_options(fps, height);
                            host->launcher.view.mods_enabled = mods;
                            host->launcher.view.busy = false;
#ifdef MSR_UWP_RUNTIME_LINKED
                            host->launcher.view.game_ready = has_game && has_module;
#endif
                            host->resize = true;
                            boot::write("launcher data inspection complete");
                        }
                    });
                }
            } catch (...) {
                boot::write("prepare_runtime worker failed");
                try {
                    if (auto self = weak.get()) self->dispatcher.RunAsync(CoreDispatcherPriority::Normal, [weak] {
                        if (auto host = weak.get()) {
                            host->launcher.view.busy = false;
                            host->launcher.view.message = "ERRO AO LER DADOS LOCAIS";
                        }
                    });
                } catch (...) {} // Dispatcher already closed.
            }
        }).detach();
    }

    void import_mods() {
        auto weak = get_weak();
        launcher.view.busy = true;
        launcher.view.message = "IMPORTANDO DO USB...";
        try {
            std::thread([weak] {
                try {
                    Apartment apartment;
                    std::string report;
                    try { report = import_usb(); }
                    catch (const hresult_error& e) {
                        OutputDebugStringW(e.message().c_str());
                        report = e.code() == HRESULT_FROM_WIN32(ERROR_DISK_FULL) ?
                            "ESPACO INSUFICIENTE" : "ERRO DE LEITURA OU COPIA USB";
                    } catch (...) { report = "ERRO AO COPIAR PACOTES"; }
                    if (auto self = weak.get()) self->dispatcher.RunAsync(CoreDispatcherPriority::Normal, [weak, report] {
                        if (auto host = weak.get()) {
                            if (host->closed) return;
                            host->launcher.view.busy = false;
                            host->launcher.view.message = report;
                        }
                    });
                } catch (...) {} // Dispatcher already closed.
            }).detach();
        } catch (...) {
            launcher.view.busy = false;
            launcher.view.message = "ERRO AO INICIAR COPIA";
        }
    }

    bool in_launcher() const {
#ifdef MSR_UWP_RUNTIME_LINKED
        return runtime.status() == 0;
#else
        return true;
#endif
    }

    void navigate(platform::LauncherKey key) {
        if (closed || suspended || !focused || !in_launcher()) return;
        using Action = platform::LauncherAction;
        const auto old_height = launcher.view.output_height;
        switch (launcher.press(key)) {
        case Action::Start:
#ifdef MSR_UWP_RUNTIME_LINKED
            if (launcher.view.game_ready) {
                boot::write("Start selected");
                try { if (!device) create_device(); }
                catch (const hresult_error& error) {
                    boot::hresult("Start: create D3D12 device", error.code());
                    release_device();
                    launcher.view.message = "ERRO AO INICIAR DIRECTX 12";
                    break;
                }
                suppress_gamepad = true;
                platform::set_pad({});
                runtime.start(local_path, game_path, launcher.view.fps, launcher.view.mods_enabled);
            }
#endif
            break;
        case Action::ImportGame:
            launcher.view.message = "DADOS DO JOGO OU MODULO AOT AUSENTES";
            break;
        case Action::ImportMods:
            import_mods();
            break;
        case Action::SaveOptions:
            if (old_height != launcher.view.output_height) resize = true;
            if (!save_options(launcher.view)) launcher.view.message = "ERRO AO SALVAR CONFIGURACOES";
            break;
        case Action::None: break;
        }
    }

    void check_device() {
        check_hresult(device->GetDeviceRemovedReason());
        if (fence->GetCompletedValue() == std::numeric_limits<UINT64>::max())
            throw_hresult(DXGI_ERROR_DEVICE_REMOVED);
    }
    void release_device() noexcept {
        boot::write("release D3D12 device");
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
        boot::write("D3D12CreateDevice: minimum feature level 11_0 (DX12)");
        check_hresult(platform::dx12::create_device(nullptr, device.put()));
        boot::write("D3D12 device created");
        D3D12_COMMAND_QUEUE_DESC q{};
        q.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
        check_hresult(device->CreateCommandQueue(&q, guid_of<ID3D12CommandQueue>(), queue.put_void()));
        boot::write("D3D12 direct queue created");
        check_hresult(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,
            guid_of<ID3D12CommandAllocator>(), allocator.put_void()));
        check_hresult(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.get(),
            nullptr, guid_of<ID3D12GraphicsCommandList>(), commands.put_void()));
        check_hresult(commands->Close());
        check_hresult(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, guid_of<ID3D12Fence>(), fence.put_void()));
        fence_event.attach(CreateEventExW(nullptr, nullptr, 0, EVENT_ALL_ACCESS));
        if (!fence_event) throw_last_error();
        boot::write("D3D12 command resources and fence created");
#ifdef MSR_PICA_DX12
        msr_pica_set_device(device.get());
        boot::write("PICA DX12 device attached");
#endif
    }
    void buffers() {
        auto b = window.Bounds();
        const double scale = logical_dpi / 96.0;
        unsigned w = std::max(1u, static_cast<unsigned>(b.Width * scale));
        unsigned h = std::max(1u, static_cast<unsigned>(b.Height * scale));
        // Resolution controls swap-chain output. PICA still renders the guest
        // framebuffer at its native size. Preserve the window aspect ratio.
        if (launcher.view.output_height) {
            w = std::clamp(unsigned(double(w) * launcher.view.output_height / h + 0.5), 1u,
                unsigned(D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION));
            h = launcher.view.output_height;
        }
        if (swap && width == w && height == h && back[0]) { resize = false; return; }
        boot::number("swap-chain width", w);
        boot::number("swap-chain height", h);
        if (!device) create_device();
        wait_gpu();
        back[0] = nullptr; back[1] = nullptr; upload = nullptr;
        if (swap) {
            boot::write("ResizeBuffers begin");
            check_hresult(swap->ResizeBuffers(2, w, h, DXGI_FORMAT_B8G8R8A8_UNORM, 0));
        } else {
            boot::write("CreateSwapChainForCoreWindow begin");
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
        boot::write("swap chain ready");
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
        boot::write("presentation buffers ready");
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
        if (in_launcher()) {
            using Key = platform::LauncherKey;
            if (p.ly > .6) p.buttons |= platform::DUp;
            if (p.ly < -.6) p.buttons |= platform::DDown;
            if (p.lx < -.6) p.buttons |= platform::DLeft;
            if (p.lx > .6) p.buttons |= platform::DRight;
            const auto down = p.buttons & ~previous_buttons;
            previous_buttons = p.buttons;
            if (down & platform::East) navigate(Key::Back);
            else if (down & platform::South) navigate(Key::Accept);
            else if (down & platform::DUp) navigate(Key::Up);
            else if (down & platform::DDown) navigate(Key::Down);
            else if (down & platform::DLeft) navigate(Key::Left);
            else if (down & platform::DRight) navigate(Key::Right);
            platform::set_pad({});
            return;
        }
        // A held Start selection must not become the first gameplay input.
        if (suppress_gamepad && !p.buttons) suppress_gamepad = false;
        if (suppress_gamepad) p = {};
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
            state.launcher = launcher.view;
#ifdef MSR_UWP_RUNTIME_LINKED
            state.runtime_linked = true;
            state.runtime_status = runtime_status;
            state.game_data_missing = !launcher.view.busy && !launcher.view.game_ready;
#endif
            if (!frontend_valid || frontend_width != width || frontend_height != height ||
                frontend_state.launcher != state.launcher ||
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
        if (!first_frame_logged) {
            first_frame_logged = true;
            boot::write("first frame presented");
        }
    }
public:
    void Initialize(CoreApplicationView const& view) {
        boot::write("Host.Initialize");
        auto weak = get_weak();
        activated_event = view.Activated(auto_revoke, [weak](auto const&, auto const&) {
            if (auto self = weak.get()) {
                boot::write("application activated");
                self->active = true;
                if (self->window) self->window.Activate();
            }
        });
        suspending_event = CoreApplication::Suspending(auto_revoke, [weak](auto const&, auto const&) {
            boot::write("application suspending");
            if (auto self = weak.get()) {
                self->suspended = true;
                platform::set_pad({});
                // Keep GPU resources alive. Suspension must not block the UI on a fence.
            }
        });
        resuming_event = CoreApplication::Resuming(auto_revoke, [weak](auto const&, auto const&) {
            boot::write("application resuming");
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
        boot::write("Host.SetWindow begin");
        window = w;
        dispatcher = w.Dispatcher();
        visible = w.Visible();
        auto weak = get_weak();
        key_event = w.KeyDown(auto_revoke, [weak](auto const&, auto const& e) {
            if (e.KeyStatus().WasKeyDown) return;
            if (auto host = weak.get()) {
                using V = Windows::System::VirtualKey;
                using K = platform::LauncherKey;
                switch (e.VirtualKey()) {
                case V::Up: host->navigate(K::Up); break;
                case V::Down: host->navigate(K::Down); break;
                case V::Left: host->navigate(K::Left); break;
                case V::Right: host->navigate(K::Right); break;
                case V::Enter: host->navigate(K::Accept); break;
                case V::Escape: host->navigate(K::Back); break;
                default: break;
                }
            }
        });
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
            boot::write("CoreWindow closed");
            if (auto self = weak.get()) {
                self->closed = true;
                platform::set_pad({});
#ifdef MSR_UWP_RUNTIME_LINKED
                self->runtime.stop();
#endif
            }
        });
        // DisplayInformation is optional for startup. Xbox can use 96 DPI if
        // this display service is unavailable; retain D3D12 presentation.
        update_dpi();
        try {
            dpi_event = DisplayInformation::GetForCurrentView().DpiChanged(auto_revoke,
                [weak](auto const&, auto const&) {
                    if (auto self = weak.get()) { self->update_dpi(); self->resize = true; }
                });
        } catch (hresult_error const& error) {
            boot::hresult("DPI event subscription unavailable", error.code());
        }
        try {
            back_event = SystemNavigationManager::GetForCurrentView().BackRequested(auto_revoke,
                [](auto const&, BackRequestedEventArgs const& args) {
                    // Gamepad polling already processes B. Consume the shell
                    // Back action so it does not return the player to Dev Home.
                    args.Handled(true);
                });
        } catch (hresult_error const& error) {
            boot::hresult("BackRequested subscription unavailable", error.code());
        }
        boot::write("Host.SetWindow complete");
    }
    void Load(hstring const&) {
        boot::write("Host.Load: artwork begin");
        try { load_backdrop(); }
        catch (hresult_error const& error) {
            boot::hresult("artwork unavailable; using fallback", error.code());
            OutputDebugStringW(L"MSR UWP: could not load mission artwork.\n");
            OutputDebugStringW(error.message().c_str());
        }
        boot::write("Host.Load: artwork complete");
        try { prepare_runtime(); }
        catch (...) {
            launcher.view.busy = false;
            launcher.view.message = "ERRO AO VERIFICAR DADOS";
        }
    }
    void Run() {
        boot::write("Host.Run entered");
        while (!closed) {
            if (visible && active && !suspended) {
                dispatcher.ProcessEvents(CoreProcessEventsOption::ProcessAllIfPresent);
                if (!closed && visible && !suspended) {
                    try { draw(); }
                    catch (hresult_error const& error) {
                        // Removal can also surface in resize, Map, Reset, or a fence wait.
                        const HRESULT hr = error.code();
                        boot::hresult("frame draw failed", hr);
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
        boot::write("Host.Uninitialize");
        closed = true;
        activated_event.revoke(); suspending_event.revoke(); resuming_event.revoke();
        size_event.revoke(); visibility_event.revoke(); focus_event.revoke();
        closed_event.revoke(); key_event.revoke(); dpi_event.revoke(); back_event.revoke();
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
    IFrameworkView CreateView() {
        boot::write("App.CreateView begin");
        auto view = make<Host>();
        boot::write("App.CreateView complete");
        return view;
    }
};
int __stdcall wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    boot::early_start();
    boot::install_handlers();
    boot::write("MSR UWP 0.3.1.0: wWinMain entered");
    try {
        init_apartment(apartment_type::multi_threaded);
        boot::write("WinRT apartment initialized");
        try {
            const auto local = Windows::Storage::ApplicationData::Current().LocalFolder().Path();
            boot::bind_local_folder(local.c_str());
        } catch (hresult_error const& error) {
            boot::hresult("LocalFolder unavailable; keeping temp boot log", error.code());
        }
        boot::write("CoreApplication.Run begin");
        CoreApplication::Run(make<App>());
        boot::write("CoreApplication.Run returned");
        boot::close();
        return 0;
    } catch (hresult_error const& error) {
        boot::hresult("fatal WinRT exception", error.code());
        OutputDebugStringW(error.message().c_str());
        boot::close();
        return static_cast<int>(error.code());
    } catch (std::exception const& error) {
        boot::write("fatal C++ exception");
        boot::write(error.what());
    } catch (...) {
        boot::write("fatal unknown exception");
    }
    boot::close();
    return static_cast<int>(E_FAIL);
}
