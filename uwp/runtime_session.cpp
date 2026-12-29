// SPDX-License-Identifier: GPL-3.0-or-later
#include "runtime_session.h"
#include "runtime_api.h"
#include <thread>
#include <vector>
#include <utility>
#ifdef _WIN32
#include <winrt/base.h>
#endif
#if defined(_WIN32) && defined(MSR_UWP_RUNTIME_LINKED)
#include "boot_log.h"
#endif
namespace {
void session_log(const char* message) noexcept {
#if defined(_WIN32) && defined(MSR_UWP_RUNTIME_LINKED)
    msr::uwp::boot_log::write(message);
#else
    (void)message;
#endif
}
// Shared by every view/session: resetting the C bridge while old kernel workers
// still run would corrupt their input, framebuffer and cancellation state.
std::atomic<bool> invoked{false};
}
void RuntimeSession::start(const std::string& folder, const std::string& dump,
                           unsigned fps, bool mods_enabled) {
    session_log("RuntimeSession.start");
    if (started_) return;
    bool expected = false;
    if (!invoked.compare_exchange_strong(expected, true)) {
        status_->store(-1);
        return;
    }
    started_ = true;
    msr_uwp_reset();
    status_->store(1);
    auto status = status_;
    try {
        std::thread([status, folder, dump, fps, mods_enabled] {
            session_log("runtime worker entered");
            try {
#ifdef _WIN32
                struct Apartment {
                    Apartment() { winrt::init_apartment(winrt::apartment_type::multi_threaded); }
                    ~Apartment() { winrt::uninit_apartment(); }
                } apartment;
#endif
                std::vector<std::string> args = {"msr-uwp", "--play", "--dump",
                    dump, "--module", "msr_aot.dll",
                    "--settings", folder + "\\user\\msr\\settings.ini",
                    "--user-dir", folder + "\\user",
                    "--fps=" + std::to_string(fps)};
                if (!mods_enabled) args.push_back("--no-mods");
                std::vector<char*> argv;
                for (auto& arg : args) argv.push_back(arg.data());
                argv.push_back(nullptr);
                session_log("calling msr_uwp_game_main");
                int result = msr_uwp_game_main(static_cast<int>(args.size()), argv.data());
                session_log(result == 0 ? "runtime returned successfully" : "runtime returned an error");
                status->store(result == 0 ? 2 : -1);
            } catch (...) { session_log("runtime worker exception"); status->store(-1); }
        // Capture no Host/RuntimeSession pointer. Until the upstream kernel can
        // join all guest/GX workers, shutdown must request cancellation without
        // joining indefinitely on the UWP UI thread. Process termination owns
        // the final cleanup; the process-wide latch prevents an unsafe restart.
        }).detach();
    } catch (...) { session_log("runtime worker creation failed"); status_->store(-1); }
}
void RuntimeSession::stop() { if (started_) msr_uwp_request_stop(); }
RuntimeSession::~RuntimeSession() { if (started_) stop(); }
