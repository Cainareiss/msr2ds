// SPDX-License-Identifier: GPL-3.0-or-later
#include "runtime_paths.h"
#include <stdio.h>
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "paths: failed line %d: %s\n", __LINE__, #x); return 1; } } while (0)
int main(void) {
    MsrRuntimePaths p;
    CHECK(msr_runtime_paths_init(&p, "/tmp/LocalState/user"));
    CHECK(!strcmp(p.logs, "/tmp/LocalState/user/logs"));
    CHECK(!strcmp(p.settings, "/tmp/LocalState/user/msr/settings.ini"));
    CHECK(!strcmp(p.saves, "/tmp/LocalState/user/native-save"));
    CHECK(!strcmp(p.game_path, "/tmp/LocalState/user/msr/game-path.txt"));
    CHECK(msr_runtime_paths_init(&p, "/tmp/Cain\xC3\xA3 games/user"));
    CHECK(!strcmp(p.settings, "/tmp/Cain\xC3\xA3 games/user/msr/settings.ini"));
    CHECK(msr_runtime_paths_init(&p, "C:\\Data\\user\\"));
    CHECK(!strcmp(p.logs, "C:\\Data\\user\\logs"));
    CHECK(msr_runtime_paths_init(&p, "/"));
    CHECK(!strcmp(p.settings, "/msr/settings.ini"));
    CHECK(msr_path_absolute("C:\\Data"));
    CHECK(msr_path_absolute("C:/Data"));
    CHECK(msr_path_absolute("\\\\server\\folder"));
    CHECK(msr_path_absolute("/data"));
    CHECK(!msr_path_absolute("C:relative"));
    CHECK(!msr_path_absolute("user"));
    CHECK(!msr_path_absolute("C"));
    CHECK(!msr_path_absolute(NULL));
    CHECK(!msr_runtime_paths_init(&p, ""));
    char excessive[MSR_PATH_CAPACITY];
    memset(excessive, 'x', sizeof excessive - 1); excessive[sizeof excessive - 1] = 0;
    CHECK(!msr_runtime_paths_init(&p, excessive));
    char exact[4];
    CHECK(msr_path_join(exact, sizeof exact, "a", "b"));
    CHECK(!strcmp(exact, "a/b"));
    CHECK(!msr_path_join(exact, sizeof exact - 1, "a", "b"));
    puts("runtime paths: passed");
    return 0;
}
