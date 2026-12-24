# MSR UWP / Xbox — initial port

This is an experimental platform layer for Xbox Series consoles in Developer Mode and Windows UWP x64. It contains no Nintendo game data. The current app is a **platform preview**, and cannot boot Metroid: Samus Returns yet.

## Included

- UWP C++/WinRT CoreWindow host and Direct3D 12 swap chain.
- Xbox gamepad polling via Windows.Gaming.Input, with a 3DS HID mapping.
- Bounds-checked decoder for the original runtime's rotated LCD scanout formats.
- Thread-safe frame and input bridge with a C API in `runtime_api.h`.
- An x64 Visual Studio UWP project and generated package icons.

The Direct3D 12 host uses a command queue, upload heap, swap-chain buffers and a fence. It currently waits for each frame to finish before reusing its upload buffer and command allocator. The preview displays color bars. Pressing a mapped controller button adds a white strip along the bottom. Once a runtime publishes a valid scanout, the host displays it with aspect ratio preserved. The host currently uses CPU scaling and a single screen.

## Build on Windows

Install Visual Studio 2022 with Desktop development with C++ and the UWP C++ tools, a Windows 10/11 SDK, and C++/WinRT headers. Open `MSR-UWP.vcxproj` in Visual Studio and select x64 / Debug or Release. The icons are checked in and can be regenerated with `python make_assets.py`.

Build and deploy to a Windows UWP target first. For Xbox, use the console's Developer Mode and the supported UWP deployment workflow. Configure package signing with a certificate whose subject matches the manifest publisher (`CN=Cainareiss`), or change the publisher to match your development certificate. No signing key is included. The project has signing disabled by default; enable it for deployment as appropriate.

## Portable checks

From this directory, with a C++17 compiler

```sh
g++ -std=c++17 -Wall -Wextra -Werror -pthread scanout.cpp pad.cpp frame_bridge.cpp runtime_api.cpp tests.cpp -o msr-uwp-tests
./msr-uwp-tests
```

These checks cover scanout rotation and bounds, controller mapping, and the bridge. They do not validate the Windows SDK build or Xbox deployment.

## Remaining work

1. Integrate the existing runtime's frame loop with `msr_uwp_publish_scanout` and feed `msr_uwp_get_hid` into its HID shared-memory update. Guest memory must be stable and readable while publishing. The current host does not start the runtime.
2. Replace or port the Vulkan renderer and compositor to a UWP-compatible graphics backend. The preview's D3D11 texture copy only presents CPU scanout; it does not implement PICA GPU rendering.
3. Adapt audio, filesystem, threading and app suspension to UWP. Use the app's writable local storage and a supported user-file import flow.
4. Adapt the ahead-of-time module build and loading strategy to Xbox's app restrictions. Upstream builds a DLL from the player's decrypted dump on a PC. UWP cannot assume arbitrary executable DLL loading from writable storage; validate a package-compatible approach before claiming support.
5. Integrate the launcher and game lifecycle, then test with user-provided game data on Windows and a physical Xbox.

The original desktop and Android builds are unchanged. Upstream licenses continue to apply. See `native/LICENSE` and `license.txt`.
