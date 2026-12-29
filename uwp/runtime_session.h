// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <memory>
#include <string>

// One runtime invocation per process. The upstream kernel owns worker threads
// that outlive main, so a completed session must not reset/restart the bridge.
class RuntimeSession {
    std::shared_ptr<std::atomic<int>> status_ = std::make_shared<std::atomic<int>>(0);
    bool started_ = false;
public:
    RuntimeSession() = default;
    RuntimeSession(const RuntimeSession&) = delete;
    RuntimeSession& operator=(const RuntimeSession&) = delete;
    RuntimeSession(RuntimeSession&&) = delete;
    RuntimeSession& operator=(RuntimeSession&&) = delete;
    void start(const std::string& local_folder, const std::string& dump,
               unsigned fps, bool mods_enabled);
    void stop();
    int status() const { return status_->load(); } // 0 idle, 1 running, 2 done, -1 failed
    ~RuntimeSession();
};
