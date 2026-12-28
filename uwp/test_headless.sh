#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT HUP INT TERM
# Use the runtime's real GPU/input/compositor headers and memory layout. Only
# the opaque Vulkan names required by disabled entry points are substituted.
mkdir -p "$tmp/vulkan"
cat > "$tmp/vulkan/vulkan.h" <<'EOF'
#pragma once
#include <stdint.h>
typedef struct VkPhysicalDevice_T* VkPhysicalDevice;
typedef struct VkDevice_T* VkDevice;
typedef struct VkQueue_T* VkQueue;
typedef struct VkFence_T* VkFence;
typedef struct VkCommandBuffer_T* VkCommandBuffer;
typedef int32_t VkResult;
#define VK_ERROR_INITIALIZATION_FAILED (-3)
EOF
"${CC:-cc}" -std=c11 -Wall -Wextra -Werror -I"$tmp" -I"$root/native/runtime" -I"$root/uwp" \
  -c "$root/uwp/video_headless.c" -o "$tmp/video-headless.o"
"${CXX:-c++}" -std=c++17 -Wall -Wextra -Werror -pthread -I"$root/native/runtime" -I"$root/uwp" \
  "$root/uwp/headless_tests.cpp" "$root/uwp/runtime_api.cpp" \
  "$root/uwp/frame_bridge.cpp" "$root/uwp/scanout.cpp" "$tmp/video-headless.o" \
  -o "$tmp/test-headless"
"$tmp/test-headless"
"${CC:-cc}" -std=c11 -Wall -Wextra -Werror "$root/uwp/runtime_paths_tests.c" -o "$tmp/test-paths"
"$tmp/test-paths"
