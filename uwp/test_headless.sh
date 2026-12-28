#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
# Only the Vulkan type names used by the disabled entry points are needed.
mkdir -p "$tmp/vulkan"
cat > "$tmp/vulkan/vulkan.h" <<'EOF'
#pragma once
#include <stdint.h>
typedef void* VkPhysicalDevice;
typedef void* VkDevice;
typedef void* VkQueue;
typedef void* VkFence;
typedef void* VkCommandBuffer;
typedef int VkResult;
#define VK_ERROR_INITIALIZATION_FAILED (-3)
EOF
cc -std=c11 -Wall -Wextra -Werror -I"$tmp" -I"$root/native/runtime" -I"$root/uwp" \
  "$root/uwp/video_headless.c" "$root/uwp/tests_headless.c" -o "$tmp/test-headless"
"$tmp/test-headless"
