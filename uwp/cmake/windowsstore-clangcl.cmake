# SPDX-License-Identifier: GPL-3.0-or-later
# Configure with Visual Studio 2022, -A x64 -T ClangCL. Keep Microsoft's UWP
# headers, C++ ABI and CRT while compiling the runtime's GNU C extensions.
set(CMAKE_SYSTEM_NAME WindowsStore)
if(NOT CMAKE_SYSTEM_VERSION)
    set(CMAKE_SYSTEM_VERSION 10.0)
endif()
set(CMAKE_VS_WINDOWS_TARGET_PLATFORM_MIN_VERSION 10.0.19041.0)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL" CACHE STRING "UWP dynamic CRT")
set(MSR_UWP_BRIDGE ON CACHE BOOL "Software runtime for the Direct3D 12 host")
set(MSR_UWP_RUNTIME_LIBRARY ON CACHE BOOL "Compile the real runtime as a static library")

# Do not set CMAKE_TRY_COMPILE_TARGET_TYPE=STATIC_LIBRARY: compiler/linker
# validation should still diagnose a missing UWP SDK or CRT configuration.
