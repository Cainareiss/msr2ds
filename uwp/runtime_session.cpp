// SPDX-License-Identifier: GPL-3.0-or-later
#include "runtime_session.h"
#include "runtime_api.h"
#include <thread>
#include <vector>
#include <utility>
void RuntimeSession::start(const std::string& folder) {
    if (started_) return;
    started_ = true;
    msr_uwp_reset();
    status_->store(1);
    auto status = status_;
    try {
        std::thread([status, folder] {
            try {
                std::vector<std::string> args = {"msr-uwp", "--play", "--dump",
                    folder + "\\game.cci", "--module", "msr_aot.dll",
                    "--settings", folder + "\\settings.ini"};
                std::vector<char*> argv;
                for (auto& arg : args) argv.push_back(arg.data());
                argv.push_back(nullptr);
                int result = msr_uwp_game_main(static_cast<int>(args.size()), argv.data());
                status->store(result == 0 ? 2 : -1);
            } catch (...) { status->store(-1); }
        }).detach();
    } catch (...) { status_->store(-1); }
}
void RuntimeSession::stop() { msr_uwp_request_stop(); }
RuntimeSession::~RuntimeSession() { if (started_) stop(); }
