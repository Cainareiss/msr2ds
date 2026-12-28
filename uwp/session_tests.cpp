// SPDX-License-Identifier: GPL-3.0-or-later
#include "runtime_session.h"
#include "runtime_api.h"
#include <cassert>
#include <chrono>
#include <cstring>
#include <thread>
static bool called = false;
extern "C" int msr_uwp_game_main(int argc, char** argv) {
    assert(argc == 8 && !std::strcmp(argv[1], "--play"));
    assert(!std::strcmp(argv[3], "C:\\local\\game.cci"));
    assert(!std::strcmp(argv[5], "msr_aot.dll"));
    called = true;
    return 0;
}
int main() {
    RuntimeSession session;
    session.start("C:\\local");
    for (int i = 0; i < 200 && session.status() == 1; ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    assert(session.status() == 2 && called);
    session.start("ignored");
    assert(session.status() == 2);
    session.stop();
    assert(msr_uwp_stop_requested());
}
