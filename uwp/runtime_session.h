// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <memory>
#include <string>

// One runtime invocation per app session. The upstream kernel owns worker
// threads and cannot currently be restarted safely in the same process.
class RuntimeSession {
    std::shared_ptr<std::atomic<int>> status_ = std::make_shared<std::atomic<int>>(0);
    bool started_ = false;
public:
    void start(const std::string& local_folder);
    void stop();
    int status() const { return status_->load(); } // 0 idle, 1 running, 2 done, -1 failed
    ~RuntimeSession();
};
