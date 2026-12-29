// SPDX-License-Identifier: GPL-3.0-or-later
#include "posix.h"
#include <windows.h>
#include <chrono>
#include <thread>
#include <cerrno>
#include <string>
#include <mutex>
#include <map>
#include <vector>
#include <memory>
#include <cstring>
#include <io.h>
namespace {
std::mutex environment_lock;
std::map<std::string, char *> environment_values;
// getenv pointers are cached by the runtime. Retain prior allocations so a
// setting changed on another thread cannot invalidate a previously read value.
std::vector<std::unique_ptr<char[]>> environment_storage;
int environment_set(const char *key, const char *value, int overwrite) {
    if (!key || !*key || std::strchr(key, '=') || !value) return EINVAL;
    std::lock_guard<std::mutex> guard(environment_lock);
    if (!overwrite && environment_values.count(key)) return 0;
    try {
        auto bytes = std::make_unique<char[]>(std::strlen(value) + 1);
        std::memcpy(bytes.get(), value, std::strlen(value) + 1);
        char *result = bytes.get(); environment_storage.push_back(std::move(bytes));
        environment_values[key] = result;
    } catch (...) { return ENOMEM; }
    return 0;
}
}
extern "C" {
int clock_gettime(clockid_t clock, timespec *out) {
    if (!out) { errno = EINVAL; return -1; }
    int64_t ns;
    if (clock == CLOCK_MONOTONIC) ns = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    else if (clock == CLOCK_REALTIME) ns = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
    else { errno = ENOTSUP; return -1; }
    out->tv_sec = time_t(ns / 1000000000); out->tv_nsec = long(ns % 1000000000); return 0;
}
int nanosleep(const timespec *duration, timespec *remaining) {
    if (!duration || duration->tv_sec < 0 || duration->tv_nsec < 0 || duration->tv_nsec >= 1000000000) { errno = EINVAL; return -1; }
    std::this_thread::sleep_for(std::chrono::seconds(duration->tv_sec) + std::chrono::nanoseconds(duration->tv_nsec));
    if (remaining) *remaining = {}; return 0;
}
int clock_nanosleep(clockid_t id, int flags, const timespec *duration, timespec *remaining) {
    if (!(flags & TIMER_ABSTIME)) return nanosleep(duration, remaining) ? errno : 0;
    timespec now{}; if (clock_gettime(id, &now)) return errno;
    int64_t ns = (int64_t(duration->tv_sec) - now.tv_sec) * 1000000000 + duration->tv_nsec - now.tv_nsec;
    if (ns > 0) std::this_thread::sleep_for(std::chrono::nanoseconds(ns));
    return 0;
}
char *msr_uwp_getenv(const char *key) {
    if (!key) return nullptr;
    std::lock_guard<std::mutex> guard(environment_lock);
    const auto found = environment_values.find(key);
    return found == environment_values.end() ? nullptr : found->second;
}
int setenv(const char *key, const char *value, int overwrite) {
    const int result = environment_set(key, value, overwrite); if (result) { errno = result; return -1; } return 0;
}
int unsetenv(const char *key) {
    if (!key || !*key || std::strchr(key, '=')) { errno = EINVAL; return -1; }
    std::lock_guard<std::mutex> guard(environment_lock); environment_values.erase(key); return 0;
}
int msr_uwp_putenv_s(const char *key, const char *value) {
    if (!value) return EINVAL;
    return *value ? environment_set(key, value, 1) : unsetenv(key) ? errno : 0;
}
int msr_uwp_putenv(const char *value) {
    if (!value) { errno = EINVAL; return -1; }
    const char *equal = std::strchr(value, '=');
    if (!equal) { errno = EINVAL; return -1; }
    const std::string key(value, equal);
    const int result = msr_uwp_putenv_s(key.c_str(), equal + 1);
    if (result) { errno = result; return -1; } return 0;
}
int msr_uwp_mkdir(const char *path, int) {
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, nullptr, 0);
    if (!n) { errno = EINVAL; return -1; }
    std::wstring wide(size_t(n), L'\0'); MultiByteToWideChar(CP_UTF8, 0, path, -1, wide.data(), n);
    return _wmkdir(wide.c_str());
}
int usleep(unsigned us) { std::this_thread::sleep_for(std::chrono::microseconds(us)); return 0; }
unsigned sleep(unsigned seconds) { std::this_thread::sleep_for(std::chrono::seconds(seconds)); return 0; }
int ftruncate(int fd, int64_t length) { const auto error = _chsize_s(fd, length); if (error) { errno = error; return -1; } return 0; }
}
