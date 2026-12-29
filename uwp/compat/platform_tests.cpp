// SPDX-License-Identifier: GPL-3.0-or-later
// Runs as a desktop test executable against the same UWP synchronization code.
#include "pthread.h"
#include <atomic>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <cerrno>
static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t changed = PTHREAD_COND_INITIALIZER;
static pthread_once_t once = PTHREAD_ONCE_INIT;
static pthread_key_t key;
static std::atomic<int> once_calls{0}, tls_exits{0};
static int ready;
static void initialize_once() { ++once_calls; }
static void destroy_value(void *value) { assert(value == reinterpret_cast<void *>(7)); ++tls_exits; }
static void *worker(void *) {
    assert(pthread_once(&once, initialize_once) == 0);
    assert(pthread_setspecific(key, reinterpret_cast<void *>(7)) == 0);
    assert(pthread_mutex_lock(&mutex) == 0);
    ready = 1;
    assert(pthread_cond_signal(&changed) == 0);
    assert(pthread_mutex_unlock(&mutex) == 0);
    pthread_exit(reinterpret_cast<void *>(42));
}
int main() {
    assert(setenv("MSR_PLATFORM_TEST", "first", 1) == 0);
    const char *retained = getenv("MSR_PLATFORM_TEST");
    assert(retained && !strcmp(retained, "first"));
    assert(setenv("MSR_PLATFORM_TEST", "second", 1) == 0);
    assert(!strcmp(retained, "first") && !strcmp(getenv("MSR_PLATFORM_TEST"), "second"));
    assert(unsetenv("MSR_PLATFORM_TEST") == 0 && !getenv("MSR_PLATFORM_TEST"));
    assert(pthread_key_create(&key, destroy_value) == 0);
    pthread_attr_t attr; assert(pthread_attr_init(&attr) == 0);
    assert(pthread_attr_setstacksize(&attr, 64u << 20) == 0);
    pthread_t thread;
    assert(pthread_mutex_lock(&mutex) == 0);
    assert(pthread_create(&thread, &attr, worker, nullptr) == 0);
    while (!ready) assert(pthread_cond_wait(&changed, &mutex) == 0);
    timespec until{}; assert(clock_gettime(CLOCK_REALTIME, &until) == 0);
    until.tv_nsec += 2000000;
    if (until.tv_nsec >= 1000000000) { until.tv_nsec -= 1000000000; ++until.tv_sec; }
    int wait_result;
    do { wait_result = pthread_cond_timedwait(&changed, &mutex, &until); } while (wait_result == 0);
    assert(wait_result == ETIMEDOUT); // legal spurious wakes retain the original deadline
    assert(pthread_mutex_unlock(&mutex) == 0);
    void *result = nullptr;
    assert(pthread_join(thread, &result) == 0 && result == reinterpret_cast<void *>(42));
    assert(pthread_once(&once, initialize_once) == 0 && once_calls == 1);
    assert(tls_exits == 1);
    assert(pthread_key_delete(key) == 0);
    timespec before{}, after{}, delay{0, 1000000};
    assert(clock_gettime(CLOCK_MONOTONIC, &before) == 0);
    assert(nanosleep(&delay, nullptr) == 0);
    assert(clock_gettime(CLOCK_MONOTONIC, &after) == 0);
    assert(after.tv_sec > before.tv_sec || (after.tv_sec == before.tv_sec && after.tv_nsec >= before.tv_nsec));
    std::puts("UWP platform synchronization: passed");
}
