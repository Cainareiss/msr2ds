# SPDX-License-Identifier: GPL-3.0-or-later
# The host is an existing MSBuild project. Export the complete native library
# closure in a plain-text file; build_runtime.ps1 writes escaped MSBuild XML.
set(MSR_UWP_LINK_ITEMS "$<TARGET_FILE:msr-native>" "$<TARGET_FILE:msr_native_imgui>"
    "$<TARGET_FILE:msr_zstd>" "$<TARGET_FILE:msr_uwp_platform>" "WindowsApp.lib" "xaudio2.lib" "d3d12.lib")
if(TARGET zlibstatic)
    list(APPEND MSR_UWP_LINK_ITEMS "$<TARGET_FILE:zlibstatic>")
endif()
if(TARGET png_static)
    list(APPEND MSR_UWP_LINK_ITEMS "$<TARGET_FILE:png_static>")
endif()
string(REPLACE ";" "\n" MSR_UWP_LINK_TEXT "${MSR_UWP_LINK_ITEMS}")
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/msr-uwp-link-$<CONFIG>.txt"
    CONTENT "${MSR_UWP_LINK_TEXT}\n")
