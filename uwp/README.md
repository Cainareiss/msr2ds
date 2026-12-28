# MSR UWP / Xbox — runtime integration

The experimental host uses Direct3D 12. The runtime now has a headless software-PICA backend that publishes the top LCD scanout to the host, consumes Xbox HID snapshots, and handles trigger press/release events. The original desktop backend remains the default.

## Status

The portable bridge and headless backend contract tests pass. A full runtime build, Windows UWP packaging and physical Xbox execution remain unverified. The host defaults to its color-bar preview. Runtime startup is available when a separately built UWP-compatible runtime library is supplied.

The UWP graphics host uploads the CPU scanout through a D3D12 command queue and fence. This stage presents the raw top screen at 400 × 240. The original widescreen compositor, bottom screen, touch UI, GPU PICA acceleration, audio adaptation and complete suspend/resume support remain to be integrated.

## Runtime build

Use the upstream native build dependencies and a 64-bit toolchain. For a desktop headless diagnostic build

```sh
cmake -S native -B build-uwp-bridge -G Ninja -DMSR_UWP_BRIDGE=ON -DMSR_OPENGL=OFF
cmake --build build-uwp-bridge
```

The executable accepts the upstream arguments, including `--play --dump <file> --module <file>`. A valid, matching recompiled module and the player's own decrypted game file are required. The desktop diagnostic has no window and publishes frames inside its own process. It still uses upstream build dependencies, including SDL and Vulkan headers.

For a static runtime library add `-DMSR_UWP_RUNTIME_LIBRARY=ON`. A WindowsStore toolchain additionally selects the packaged-module loader. The runtime must be ported and compiled against UWP-compatible versions of its dependencies before it can link into the UWP project. The existing desktop build is insufficient for that purpose. In particular, upstream POSIX threading and atomics, filesystem paths, audio, process APIs and Windows desktop calls still need adaptation.

## UWP host

Open `MSR-UWP.vcxproj` in Visual Studio with the UWP C++ tools, Windows SDK and C++/WinRT headers. Select x64. The default build shows color bars and controller input.

Once a compatible static runtime and its dependencies have been built, set the MSBuild properties `MSRRuntimeLibrary` and `MSRRuntimeDependencies` to the library path and its semicolon-separated link dependencies. Optionally set `MSRGameModule` to the locally generated, matching `msr_aot.dll` to include it in the development package. The host then starts the runtime on a worker thread with `game.cci` and `settings.ini` in the app's local folder. A red strip indicates a failed runtime exit. File import and diagnostic UI remain pending.

The packaged loader accepts only `msr_aot.dll` from the package. The game module must match the dump and runtime hashes. Keep game data and generated code private. No game data or signing key is included in this repository. Configure a development signing certificate matching the manifest publisher before deploying. Xbox deployment and module loading require physical-device verification.

## Checks

From the repository root, on a system with C and C++17 compilers

```sh
sh uwp/test_headless.sh
g++ -std=c++17 -Wall -Wextra -Werror -pthread uwp/scanout.cpp uwp/pad.cpp uwp/frame_bridge.cpp uwp/runtime_api.cpp uwp/tests.cpp -o /tmp/msr-uwp-tests
/tmp/msr-uwp-tests
g++ -std=c++17 -Wall -Wextra -Werror -pthread uwp/session_tests.cpp uwp/runtime_session.cpp uwp/runtime_api.cpp uwp/frame_bridge.cpp uwp/scanout.cpp uwp/pad.cpp -o /tmp/msr-uwp-session-tests
/tmp/msr-uwp-session-tests
```

The headless contract test uses a minimal Vulkan type header and mocked runtime callbacks. The other tests exercise scanout bounds, controller mapping, frame exchange and session invocation. These checks do not boot the game.

## Remaining work

1. Build the entire runtime with a UWP-compatible toolchain and dependencies.
2. Adapt writable paths to app local storage and add user-file import.
3. Validate packaged AOT loading and game boot on Windows UWP and Xbox.
4. Integrate audio, the single-screen compositor, menu navigation and save handling.
5. Implement device-loss handling and reliable suspend/resume for runtime workers.

Upstream licenses remain applicable. See `native/LICENSE` and `license.txt`.
