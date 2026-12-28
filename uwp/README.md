# MSR UWP / Xbox — runtime integration

This experimental port uses **Direct3D 12 only** for UWP presentation. The host receives CPU-rendered PICA scanout through a frame bridge and supplies Xbox controller snapshots to the runtime. The upstream desktop build remains the default when `MSR_UWP_BRIDGE` is off.

## Current behavior

Without a linked runtime, the host displays a diagnostic screen with the platform, runtime and controller status. With a runtime library linked, it distinguishes waiting for the first valid frame, a failed session and a completed session. Linking a library or displaying this screen does not establish that the game has booted.

![Offscreen capture of the diagnostic frontend](docs/frontend.png)

**Image provenance:** `docs/frontend.png` is an offscreen capture of `frontend.cpp`, made with the shared CPU renderer used by the host. It is not a screenshot of a running UWP app, an Xbox, a Direct3D 12 presentation test or a running game. `capture_frontend.cpp` renders the same default screen to a PPM file without starting the runtime.

When the runtime publishes a valid frame, the host uploads it through a D3D12 command queue, resource transitions and a fence. Presentation currently shows the raw top LCD at **400 × 240**, fitted to the window. The bottom LCD is decoded and passed to the compositor to update menu/HUD classification, input mapping and trigger-related state. Its pixels and the compositor's quads are **not rendered** by the host. Widescreen composition, bottom-screen presentation and a touch UI remain unfinished.

## Software runtime build

`MSR_UWP_BRIDGE=ON` selects the software PICA pipeline and headless scanout adapter. It excludes the Vulkan and OpenGL renderers, shader generator/compiler steps, ImGui Vulkan backend, Vulkan queue/renderpass helpers and desktop launcher. Transfer hooks retain the existing CPU copy paths. The shared settings/overlay logic remains available without a graphics backend.

Vulkan **headers** remain a compile-time dependency because shared interfaces still declare Vulkan types. This configuration does not require linking the Vulkan loader or a Vulkan graphics driver. When built through `MSR_SDL3_SOURCE`, SDL's render/GPU backends are disabled, including its Direct3D 11 backend; the UWP host owns Direct3D 12 presentation.

For a desktop headless diagnostic build, use a 64-bit GCC/Clang toolchain, CMake, SDL3, Vulkan headers, zstd and the other upstream native dependencies:

```sh
cmake -S native -B build-uwp-bridge -G Ninja \
  -DMSR_UWP_BRIDGE=ON \
  -DMSR_SDL3_SOURCE=/path/to/SDL3
cmake --build build-uwp-bridge --target msr-native
python3 uwp/check_headless_runtime.py build-uwp-bridge/msr-native
```

The executable accepts upstream arguments such as `--play --dump <file> --module <file>`, plus `--user-dir <writable-root>`. It has no window and publishes frames inside its own process. Loading a game requires the player's own decrypted game dump and a matching recompiled module. The check script needs neither: it checks ELF graphics imports and argument error paths.

`-DMSR_UWP_RUNTIME_LIBRARY=ON` creates a static library target. A WindowsStore toolchain additionally selects the packaged-module loader. **A Linux archive or a desktop Windows library is not a UWP-compatible runtime library.** The runtime and its dependencies still need to be ported, compiled and linked for the host's x64 UWP ABI.

## UWP host and files

Open `MSR-UWP.vcxproj` in Visual Studio with the UWP C++ tools, Windows SDK and C++/WinRT headers, and select x64. The default build contains the diagnostic frontend. It does not contain the game runtime or game data.

After building a compatible runtime, set `MSRRuntimeLibrary` to its static library and `MSRRuntimeDependencies` to its semicolon-separated link dependencies. Set `MSRGameModule` to the locally generated, matching `msr_aot.dll` to include that module in the development package. Do not substitute the CI link-probe library for the real runtime.

The host starts one runtime session per process on a worker thread. It passes the following locations, where `LocalFolder` is `ApplicationData.Current.LocalFolder`:

| Purpose | Location |
| --- | --- |
| Game dump | `LocalFolder/game.cci` |
| Writable user root | `LocalFolder/user` |
| Settings | `LocalFolder/user/msr/settings.ini` |
| Logs | `LocalFolder/user/logs` |
| Native saves | `LocalFolder/user/native-save` |
| Remembered dump path | `LocalFolder/user/msr/game-path.txt` |
| AOT module | Package file `msr_aot.dll` |

The packaged runtime requires an absolute `--user-dir`; the host supplies it. Core settings, log, save and mod-root paths are derived from that directory. The remaining upstream platform services still require a UWP audit. An in-app file importer is not implemented yet.

The packaged loader accepts only `msr_aot.dll` from the package and retains the dump/runtime compatibility checks. No game data, generated game module or signing key is included in the repository. Configure a development signing certificate matching the manifest publisher before deployment. Packaging, installation, module loading and physical Xbox behavior require separate verification.

Host lifecycle handling clears stale controller state and handles visibility/focus changes. Closing requests runtime cancellation, and a process-wide latch prevents a second session from resetting bridge state while old workers could still exist. This is not a complete guest-worker shutdown, suspend/resume or device-loss recovery implementation.

## Verification

The workflow in [`.github/workflows/uwp-port.yml`](../.github/workflows/uwp-port.yml) separates three kinds of evidence. Consult the result and logs of the relevant commit's run; the table describes coverage, not a claim that a particular run passed.

| Job | Coverage | Does not establish |
| --- | --- | --- |
| `portable` | Scanout bounds, HID/frame exchange, paths, session invocation/lifetime, frontend rendering and headless-backend contracts; offscreen frontend artifact | Windows/UWP ABI, D3D12 execution or game boot |
| `windows-host` | Compiles the actual x64 UWP/D3D12 host and the optional-runtime link path | A compiled real runtime, installed/signed package or Xbox execution |
| `headless-runtime` | Builds and links the complete software runtime on Linux, checks for graphics-driver imports and exercises argument error paths | UWP compatibility, game loading, audio playback or gameplay |

The Windows **runtime-link probe** implements only `msr_uwp_game_main` returning an error. Its purpose is to compile and link `runtime_session.cpp` and the `MSRRuntimeLibrary` configuration with separate intermediates. It does not implement, simulate or execute the game runtime, and its output is not a distributable game build.

Portable checks can also be run locally:

```sh
cmake -S uwp -B build-portable -DCMAKE_BUILD_TYPE=Debug
cmake --build build-portable
ctest --test-dir build-portable --output-on-failure
build-portable/msr-uwp-capture frontend.ppm
```

The headless contract test compiles the actual adapter with a minimal Vulkan type header and mocked runtime callbacks. Session tests substitute the runtime entry point. These tests deliberately require no game assets.

## Remaining integration work

1. Replace or isolate the remaining SDL3 facilities: official SDL3 does not support WinRT/UWP. Audio/input/event services still use its API.
2. Port pthread/POSIX synchronization, timing, GNU atomics/TLS and desktop process/filesystem calls; validate the guest's 4 GiB memory strategy in AppContainer.
3. Produce and link the real runtime and generated module with a compatible x64 UWP toolchain/ABI, then verify package loading and game boot on Windows and Xbox.
4. Adapt audio, complete bottom-screen/widescreen composition and touch/menu input, and validate saves with actual game execution.
5. Implement coordinated worker shutdown, runtime suspend/resume and D3D12 device-loss recovery; verify these on hardware.

Upstream licenses remain applicable. See `native/LICENSE` and `license.txt`.
