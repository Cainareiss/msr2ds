# SPDX-License-Identifier: GPL-3.0-or-later
# Configure with Ninja inside the x64 UWP developer environment. Visual Studio's
# UWP project generator does not install a ClangCL platform toolset wrapper.
# clang-cl itself supports the MSVC ABI, SDK headers and the runtime's GNU C.
set(CMAKE_SYSTEM_NAME WindowsStore)
set(CMAKE_SYSTEM_PROCESSOR AMD64)
if(NOT CMAKE_SYSTEM_VERSION)
    set(CMAKE_SYSTEM_VERSION 10.0)
endif()
set(CMAKE_VS_WINDOWS_TARGET_PLATFORM_MIN_VERSION 10.0.19041.0)
set(CMAKE_C_COMPILER clang-cl CACHE FILEPATH "UWP C compiler")
set(CMAKE_CXX_COMPILER clang-cl CACHE FILEPATH "UWP C++ compiler")
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL" CACHE STRING "UWP dynamic CRT")
# Ninja has no UWP .props import to supply API-family and AppContainer settings.
# Apply them before compiler checks and to third-party source dependencies too.
set(CMAKE_C_FLAGS_INIT "/DWINAPI_FAMILY=WINAPI_FAMILY_APP /D_WIN32_WINNT=0x0A00 /DWINVER=0x0A00")
set(CMAKE_CXX_FLAGS_INIT "${CMAKE_C_FLAGS_INIT}")
# CMake's Clang ABI probe deliberately clears STANDARD_LIBRARIES. Supply the
# UWP umbrella import library as a linker default too, so that probe can link
# the Store CRT without falling back to desktop APIs or skipping the check.
set(CMAKE_EXE_LINKER_FLAGS_INIT "/APPCONTAINER /DEFAULTLIB:WindowsApp.lib")
set(CMAKE_SHARED_LINKER_FLAGS_INIT "/APPCONTAINER /DEFAULTLIB:WindowsApp.lib")
set(CMAKE_MODULE_LINKER_FLAGS_INIT "/APPCONTAINER /DEFAULTLIB:WindowsApp.lib")
set(MSR_UWP_BRIDGE ON CACHE BOOL "Software runtime for the Direct3D 12 host")
set(MSR_UWP_RUNTIME_LIBRARY ON CACHE BOOL "Compile the real runtime as a static library")

# Do not set CMAKE_TRY_COMPILE_TARGET_TYPE=STATIC_LIBRARY: compiler/linker
# validation should still diagnose a missing UWP SDK or CRT configuration.
