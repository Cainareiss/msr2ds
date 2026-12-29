// SPDX-License-Identifier: GPL-3.0-or-later
#include "runtime_session.h"
#include "runtime_api.h"
#include <cassert>
#include <chrono>
#include <cstring>
#include <thread>
#include <type_traits>

static std::atomic<int> calls{0};
static std::atomic<bool> finish{false}, returned{false};

static bool await(const std::atomic<bool>& flag) {
    for (int i = 0; i < 200 && !flag.load(); ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    return flag.load();
}
extern "C" int msr_uwp_game_main(int argc, char** argv) {
    assert((argc == 11 || argc == 12) && argv[argc] == nullptr);
    assert(!std::strcmp(argv[2], "--dump") && !std::strcmp(argv[4], "--module"));
    if (argc == 12) {
        assert(!std::strcmp(argv[3], "C:\\local\\game.cci"));
        assert(!std::strcmp(argv[10], "--fps=30"));
        assert(!std::strcmp(argv[11], "--no-mods"));
    } else {
        assert(!std::strcmp(argv[3], "D:\\package folder\\game.cci"));
        assert(!std::strcmp(argv[10], "--fps=120"));
    }
    assert(!std::strcmp(argv[1], "--play"));
    assert(!std::strcmp(argv[5], "msr_aot.dll"));
    assert(!std::strcmp(argv[6], "--settings"));
    assert(!std::strcmp(argv[7], "C:\\local\\user\\msr\\settings.ini"));
    assert(!std::strcmp(argv[8], "--user-dir"));
    assert(!std::strcmp(argv[9], "C:\\local\\user"));
    ++calls;
    for (int i = 0; i < 200 && !finish.load() && !msr_uwp_stop_requested(); ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    assert(finish.load() || msr_uwp_stop_requested());
    returned.store(true);
    return 0;
}
int main(int argc, char**) {
    static_assert(!std::is_copy_constructible_v<RuntimeSession>);
    static_assert(!std::is_move_constructible_v<RuntimeSession>);
    RuntimeSession idle;
    idle.stop();
    assert(!msr_uwp_stop_requested());
    if (argc > 1) {
        // Run in a fresh process to exercise destruction while the worker is live.
        {
            RuntimeSession session;
            session.start("C:\\local", "C:\\local\\game.cci", 30, false);
        }
        assert(msr_uwp_stop_requested());
        assert(await(returned));
    } else {
        RuntimeSession session;
        session.start("C:\\local", "D:\\package folder\\game.cci", 120, true);
        assert(session.status() == 1);
        session.start("ignored", "ignored", 60, true);
        RuntimeSession other;
        other.start("must not reset the active runtime", "ignored", 60, true);
        assert(other.status() == -1);
        other.stop();
        assert(!msr_uwp_stop_requested());
        finish.store(true);
        for (int i = 0; i < 200 && session.status() == 1; ++i)
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        assert(session.status() == 2 && returned.load());
        session.stop();
        assert(msr_uwp_stop_requested());
    }
    RuntimeSession restart;
    restart.start("must not restart a completed runtime", "ignored", 60, true);
    assert(restart.status() == -1 && msr_uwp_stop_requested());
    assert(calls.load() == 1);
}
