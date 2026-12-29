# MSR UWP / Xbox — runtime integration

The experimental Xbox port uses **Direct3D 12** for PICA rasterization and presentation. The UWP host and the native runtime share the same D3D12 device. Both host and Windows graphics tests request feature level 11.0 through `dx12_requirements.h`, matching the DirectX 12 capability exposed to UWP on Xbox Series X|S. This does not select a Direct3D 11 backend. The portable Linux build exercises the CPU reference path.

## Graphics pipeline

The packaged build enables `MSR_PICA_DX12`. The Windows SDK's FXC compiler builds [pica_dx12.hlsl](pica_dx12.hlsl) into the runtime at build time. No shader compiler or secondary graphics backend is required on the console.

1. The CPU executes the guest vertex program, assembles primitives, clips them and projects them into screen coordinates in [pica_sw.c](../native/runtime/pica_sw.c).
2. [pica_batch.cpp](pica_batch.cpp) snapshots registers, textures, vertices and lookup tables. It bins triangles into 8 × 8 tiles in submission order. Compatible draws share a dispatch. Framebuffer changes, overlapping guest reads and command-list completion drain the batch.
3. [pica_device.cpp](pica_device.cpp) submits the packed buffers to a D3D12 compute queue. Each shader thread processes one pixel, including perspective interpolation, three texture units, six TEV stages, lighting, fog, alpha, depth, stencil and blending. The shader writes packed Morton-order color and depth data.
4. After a fence completes, the runtime copies the result into guest memory for GSP transfers. The headless scanout adapter publishes frames to the host. The host presents the top screen with D3D12 and sends controller state back to the runtime.

The batch has limits of 512 draws, 65,536 binned triangles, 1,048,576 tile references and 32 MiB of input. Unsupported layouts such as RGB8 render targets, unaligned surfaces, render-to-texture feedback and oversized draws use the CPU. Invalid guest memory ranges are rejected. If a dispatch fails, the CPU replays the saved state before processing later draws. The WARP adapter is selected explicitly in the Windows tests only.

### Verification and performance

Pass `-TestPica` to [build_runtime.ps1](build_runtime.ps1) to link the [D3D12 tests](tests/pica_dx12_tests.cpp) against the same packaged runtime library. They run synthetic cases on Windows WARP and compare output bytes against the CPU renderer, checking completed dispatch counters to detect silent fallback. Hardware performance, Xbox deployment and game boot require separate testing.

On the console, inspect the cumulative `PICA DX12` log entries. `draws`, `triangles` and `batches` count completed GPU work. `software` counts rejected submissions and `replay` counts previously queued draws recovered by the CPU. `sync-us` measures elapsed CPU time inside the dispatch, including uploads, fence wait and readback. `transfer-bytes` counts the packet plus both directions of surface traffic. These transfers and CPU vertex processing can still limit frame rate.

## Runtime and platform architecture

A `WindowsStore` build additionally selects `MSR_UWP_PACKAGED` and builds `msr-native` as a static library. Its platform services are implemented in [`compat/`](compat/):

| Service | Packaged implementation |
| --- | --- |
| SDL-facing runtime calls | A source compatibility subset in `sdl_platform.cpp` and local `SDL3/` headers; no desktop SDL binary |
| Threads and synchronization | pthread-facing compatibility backed by C++/Windows primitives; the host reserves a 64 MiB default thread stack for guest workers |
| POSIX-facing calls | Timing, directory enumeration, environment and file-operation adapters for the calls used by the runtime |
| Audio | Stereo PCM16 output through an XAudio2 source voice and the default playback device |
| Local saves | Actual filesystem reads/writes under the app's writable user root; packaged replacement uses `ReplaceFileFromAppW`/`MoveFileFromAppW` |
| Logging and memory information | UWP-specific logging and `MemoryManager` queries |
| Cloud save sync, Discord IPC and local multi-process co-op | Disabled in packaged builds; no desktop processes or IPC clients are launched |

The compatibility layer is a supported subset for this runtime, not a complete replacement for SDL or POSIX. Unsupported desktop actions remain unavailable. Opening folders through the desktop shell reports that it is unavailable; the packaged mods path does not search another application's Azahar data directory. Online co-op's desktop network dependency path is also excluded.

Guest memory keeps its **4 GiB virtual address reservation**. The UWP path initially commits the first **512 MiB** covering the defined guest windows. Additional guest regions and buffers used for file I/O receive explicit commits. It uses `VirtualAllocFromApp` rather than the desktop access-violation commit handler. This is a memory-management implementation, not a demonstration that all guest mappings or Xbox memory budgets are already validated.

Shared interfaces still need Vulkan **headers** for their types, but this build does not link the Vulkan graphics loader. When building the separate Linux bridge, upstream SDL can still provide host services with its graphics backends disabled. Packaged UWP uses the compatibility target instead.

## Building the real UWP runtime

Use Windows x64 with Visual Studio C++/UWP tools, the Windows SDK and Store CRT, C++/WinRT headers, LLVM `clang-cl`, CMake, Ninja and MSBuild. The runtime's GNU C constructs require the Clang frontend; the generated libraries use the MSVC ABI. [`build_runtime.ps1`](build_runtime.ps1) initializes the UWP developer environment and selects [`cmake/windowsstore-clangcl.cmake`](cmake/windowsstore-clangcl.cmake).

Provide source checkouts for zstd and Vulkan-Headers. zlib and libpng are optional source dependencies; the real-runtime CI enables both. Dependencies are built with the same WindowsStore toolchain. A Linux archive, MinGW archive or desktop SDL library is not a substitute for these UWP libraries.

Example from the repository root, with paths and SDK version adjusted to the installed tools:

```powershell
$sdk = "10.0.26100.0"
./uwp/build_runtime.ps1 -WindowsSdkVersion $sdk `
  -ZstdSource C:/src/zstd -VulkanHeaders C:/src/Vulkan-Headers `
  -ZlibSource C:/src/zlib -PngSource C:/src/libpng `
  -BuildRoot ./build-uwp-runtime -TestPica

$props = (Resolve-Path ./build-uwp-runtime/msr-uwp-runtime-Release.props).Path
msbuild uwp/MSR-UWP.vcxproj /m /t:Rebuild `
  /p:Configuration=Release /p:Platform=x64 `
  "/p:WindowsTargetPlatformVersion=$sdk" "/p:MSRRuntimeProps=$props" `
  /p:GenerateAppxPackageOnBuild=false /p:AppxPackageSigningEnabled=false
```

The real-runtime CI also packs and unpacks an unsigned x64 development MSIX and checks its contents against the staging directory. It contains the host and linked runtime. A matching packaged AOT module and user-provided data are needed for gameplay.

The script exports the actual runtime library and its complete link dependencies to `msr-uwp-runtime-Release.props`. The host imports this file through `MSRRuntimeProps`. Use this props file to activate the host’s shared compute device. Manual library parameters are reserved for the link probe. The standalone host project also builds without a linked runtime.

The **runtime-link probe** in `tests/` only returns an error from `msr_uwp_game_main`. It checks the optional host linkage path, not the real runtime. Do not package it as the game runtime. The real-runtime build workflow does not use this probe.

## Game data and frontend

![Themed frontend with missing game data](docs/frontend.png)

*Offscreen capture from the shared frontend renderer, configured for a linked runtime with missing game data. This is not an Xbox screenshot, a running UWP/D3D12 session or gameplay.*

The themed frontend is drawn by the shared CPU renderer in `frontend.cpp` and presented by D3D12. WIC decodes the packaged `Assets/mission.png` once; the host caches the composed screen until state or dimensions change. Font masks are embedded with their [DejaVu license](third_party/DejaVu-LICENSE.txt). Neither WIC nor the font renderer introduces another graphics backend.

The frontend offers **Iniciar**, **Mods**, and **Configurações** with keyboard and Xbox controller navigation. The application starts the runtime only after Iniciar is selected. It looks for `game.cci` in the installed package first, then LocalFolder, and requires the matching packaged AOT module.

FPS options are 30, 60, 90, 120, and 144, passed to the real runtime as `--fps=N`. Output options are Automatic, 720p, 1080p, 1440p, and 2160p. They resize the presentation swap chain. Internal PICA resolution remains native. Requested FPS depends on hardware throughput and the output refresh rate. Settings persist under LocalFolder.

The Mods page imports unpacked folders from `MSR/mods/<name>/` and `MSR/textures/<name>/` on a removable drive. Game mods support the upstream `romfs/`, `romfs_ext/`, `code.ips` and `code.bps` formats. Texture packs use `tex1_*.png` and optional `pack.json`. Import creates each pack in a staging folder before moving it into `LocalFolder/user/mods/game` or `textures`. Existing named packs are preserved. New packs activate on the next start unless the user disables Mods in the menu. USB import still needs physical Xbox validation.

PICA DX12 uses the upstream asynchronous PNG loader and legacy/new texture hash lookup. Its replacement cache is limited to 32 MiB. Replacement images are resampled to at most 1024 pixels per axis to bound uploads. UWP rejects PNGs larger than 4096 pixels per axis or 64 MiB compressed. The guest's texture bytes remain unchanged. Unsupported software-rendered draws continue to use the original textures. The PNG loader has a separate 64 MiB retention budget, and decoding workers temporarily use additional memory.

Set `MSRGameModule` to the player's locally generated, matching x64 UWP `msr_aot.dll` to include it in a development package. The packaged loader accepts that module name through `LoadPackagedLibrary` and retains the dump/runtime compatibility checks. The repository and public CI contain no game dump, recompiled game module or signing key. A private local package may include the owner-provided dump and a separately generated matching module. Set `MSRGameDump` when using MSBuild to embed the dump as `game.cci`.

| Purpose | Location |
| --- | --- |
| Game dump | Packaged `game.cci`, then `LocalFolder/game.cci` |
| Writable user root | `LocalFolder/user` |
| Settings | `LocalFolder/user/msr/settings.ini` |
| Logs | `LocalFolder/user/logs` |
| Native saves | `LocalFolder/user/native-save` |
| Remembered dump path | `LocalFolder/user/msr/game-path.txt` |
| Matching AOT module | Package file `msr_aot.dll` |

The host supplies an absolute `--user-dir`; core settings, logs, saves and mod paths derive from it. A game-dump picker is not implemented; the Mods page imports supported data packs from removable storage. Local save code remains active even though cloud synchronization is disabled. Actual save/load behavior and non-ASCII filesystem paths still require game-level validation.

## Startup diagnostics

Version 0.3.1 corrects the incompatible feature-level-12.0 request that prevented startup on Xbox UWP. The Windows regression fixture rejects that former request and accepts the same shared D3D12 initialization helper used by the host. WARP comparisons now also use that helper.

`boot.log` is opened at the first statements of `wWinMain`, before WinRT and graphics, then bound to **LocalState/boot.log**. It records activation, data inspection, D3D12 device and swap-chain creation, first presentation, Start selection and runtime-worker entry. Each record is flushed. The previous launch is preserved as **LocalState/boot.previous.log**. If LocalState cannot be opened, the fallback is **TempState/MSR-UWP-Boot/boot.log**, obtained through `GetTempPathW`.

These host logs are separate from `LocalState/user/logs/runtime-*.log`, which begin only when the game runtime starts. HRESULT, ordinary C++ exceptions, and best-effort unhandled-exception/terminate records are included. Loader failures before `wWinMain`, fail-fast and OS termination may still bypass application logging. Use Xbox Device Portal's application file explorer for the app's LocalState if activation still fails.

DPI services are optional during startup and fall back to 96 DPI. The host consumes the shell BackRequested action while its existing gamepad path handles B, preventing a normal back press from returning to Dev Home.

## Verification and captures

The [real-runtime workflow](../.github/workflows/uwp-runtime.yml) builds native sources and their UWP dependencies, links the actual host, and audits the final executable's direct imports. The audit requires `d3d12.dll`, rejects other graphics backends and desktop SDL/pthread DLLs, and checks for desktop process, shell and vectored-exception APIs. It is a build-time check, not a substitute for AppContainer execution, Windows App Certification Kit checks or hardware tests.

Portable checks cover scanout bounds, controller/frame exchange, runtime paths, session lifetime, frontend states, BMP decoding and the headless adapter contract. Run them locally with:

```sh
cmake -S uwp -B build-portable -DCMAKE_BUILD_TYPE=Debug
cmake --build build-portable
ctest --test-dir build-portable --output-on-failure
```

The shared renderer can produce an **offscreen** capture without opening game data or starting the runtime:

```sh
magick uwp/Assets/mission.png -type TrueColor BMP3:mission.bmp
build-portable/msr-uwp-capture frontend.ppm mission.bmp --runtime-linked
magick frontend.ppm frontend.png
```

`--runtime-linked` selects the linked-build UI with missing game data. It does not prove that a runtime was linked or executed by the capture tool. Omit the flag for the unlinked state. The BMP input is optional; without it the utility renders a plain background. `-type TrueColor` is needed when the PNG uses an indexed palette, because the capture loader accepts uncompressed 24/32-bit BMP.

Captures from this utility are output of the **same frontend renderer used by the host**, not screenshots from an Xbox, a running UWP app, a D3D12 presentation test or gameplay. Session tests substitute the runtime entry point; the headless adapter test substitutes callback dependencies. Neither requires game assets.

The separate Linux software-runtime check can build the full native executable and exercise argument error paths without a dump. Its successful link does not establish WindowsStore compatibility.

## Remaining validation and implementation

- Check the current commit’s WindowsStore build, WARP comparison results, import audit and MSIX packaging logs. Measure frame time and readback cost on Xbox Series S hardware.
- Build and package a matching game AOT module, install a signed development package, and verify dump loading and game boot. No successful Xbox hardware execution is established by the frontend or portable tests.
- Presentation currently fits the raw **400 × 240 top LCD** to the window. Bottom-screen data updates compositor/menu classification, but its pixels and the compositor's quads are not presented. Widescreen composition, bottom-screen display and touch UI remain unfinished.
- Validate audible playback, timing, filesystem persistence and the memory budget during actual game execution.
- Complete coordinated guest/GX-worker shutdown and runtime suspend/resume. Closing requests cancellation, and a process-wide latch prevents an unsafe second invocation; workers are not all joined yet. The host handles focus/visibility changes and has D3D12 device-loss recovery paths, which still need execution tests.

Configure a development certificate matching the manifest publisher before deployment. Upstream licenses remain applicable; see `native/LICENSE` and `license.txt`.
