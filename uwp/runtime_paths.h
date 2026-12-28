// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <stddef.h>
#include <string.h>

enum { MSR_PATH_CAPACITY = 4096 };
typedef struct MsrRuntimePaths {
    char root[MSR_PATH_CAPACITY], logs[MSR_PATH_CAPACITY];
    char msr[MSR_PATH_CAPACITY], settings[MSR_PATH_CAPACITY];
    char saves[MSR_PATH_CAPACITY], game_path[MSR_PATH_CAPACITY];
} MsrRuntimePaths;

static inline int msr_path_absolute(const char *p) {
    if (!p || !*p) return 0;
    return p[0] == '/' || (p[0] == '\\' && p[1] == '\\') ||
        (((p[0] >= 'A' && p[0] <= 'Z') || (p[0] >= 'a' && p[0] <= 'z')) &&
         p[1] == ':' && (p[2] == '/' || p[2] == '\\'));
}
static inline int msr_path_join(char *out, size_t capacity, const char *root, const char *leaf) {
    size_t n = strlen(root), m = strlen(leaf);
    const int separator = n && root[n - 1] != '/' && root[n - 1] != '\\';
    if (!n || n >= capacity || m >= capacity - n || (size_t)separator >= capacity - n - m) return 0;
    memcpy(out, root, n);
    if (separator) out[n++] = '/';
    memcpy(out + n, leaf, m + 1);
    return 1;
}
// Builds every writable path from one root; rejects truncation and empty roots.
static inline int msr_runtime_paths_init(MsrRuntimePaths *out, const char *root) {
    if (!out || !root || !*root || strlen(root) >= sizeof out->root) return 0;
    memcpy(out->root, root, strlen(root) + 1);
    return msr_path_join(out->logs, sizeof out->logs, root, "logs") &&
        msr_path_join(out->msr, sizeof out->msr, root, "msr") &&
        msr_path_join(out->settings, sizeof out->settings, root, "msr/settings.ini") &&
        msr_path_join(out->saves, sizeof out->saves, root, "native-save") &&
        msr_path_join(out->game_path, sizeof out->game_path, root, "msr/game-path.txt");
}
