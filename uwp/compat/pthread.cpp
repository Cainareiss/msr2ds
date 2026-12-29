// SPDX-License-Identifier: GPL-3.0-or-later
#include "pthread.h"
#include <atomic>
#include <thread>
#include <exception>
#include <cerrno>
#include <new>
#include <limits>
#include <climits>

struct MsrThread {
    std::atomic<unsigned> references{2};
    std::thread worker;
    void *(*run)(void *);
    void *argument, *result{};
};
static thread_local MsrThread *current_thread;
struct ThreadExit { void *value; };
static void release(MsrThread *t) { if (t->references.fetch_sub(1) == 1) delete t; }
static void run_thread(MsrThread *t) {
    current_thread = t;
    try { t->result = t->run(t->argument); }
    catch (const ThreadExit &exit) { t->result = exit.value; }
    current_thread = nullptr;
    release(t);
}
extern "C" {
int pthread_mutex_init(pthread_mutex_t *m, const pthread_mutexattr_t *) { InitializeSRWLock(m); return 0; }
int pthread_mutex_destroy(pthread_mutex_t *) { return 0; }
int pthread_mutex_lock(pthread_mutex_t *m) { AcquireSRWLockExclusive(m); return 0; }
int pthread_mutex_trylock(pthread_mutex_t *m) { return TryAcquireSRWLockExclusive(m) ? 0 : EBUSY; }
int pthread_mutex_unlock(pthread_mutex_t *m) { ReleaseSRWLockExclusive(m); return 0; }
int pthread_cond_init(pthread_cond_t *c, const pthread_condattr_t *) { InitializeConditionVariable(c); return 0; }
int pthread_cond_destroy(pthread_cond_t *) { return 0; }
int pthread_cond_wait(pthread_cond_t *c, pthread_mutex_t *m) { return SleepConditionVariableSRW(c, m, INFINITE, 0) ? 0 : EINVAL; }
int pthread_cond_timedwait(pthread_cond_t *c, pthread_mutex_t *m, const timespec *until) {
    if (!until || until->tv_nsec < 0 || until->tv_nsec >= 1000000000) return EINVAL;
    timespec now{}; clock_gettime(CLOCK_REALTIME, &now);
    const int64_t remaining = (int64_t(until->tv_sec) - now.tv_sec) * 1000000000 + until->tv_nsec - now.tv_nsec;
    if (remaining <= 0) return ETIMEDOUT;
    const uint64_t ms = (uint64_t(remaining) + 999999) / 1000000;
    const DWORD wait = ms >= INFINITE ? INFINITE - 1 : DWORD(ms);
    if (SleepConditionVariableSRW(c, m, wait, 0)) return 0;
    return GetLastError() == ERROR_TIMEOUT ? ETIMEDOUT : EINVAL;
}
int pthread_cond_signal(pthread_cond_t *c) { WakeConditionVariable(c); return 0; }
int pthread_cond_broadcast(pthread_cond_t *c) { WakeAllConditionVariable(c); return 0; }
static BOOL CALLBACK once_call(PINIT_ONCE, PVOID p, PVOID *) { (*static_cast<void (**)(void)>(p))(); return TRUE; }
int pthread_once(pthread_once_t *once, void (*fn)(void)) { return InitOnceExecuteOnce(once, once_call, &fn, nullptr) ? 0 : EINVAL; }
int pthread_key_create(pthread_key_t *key, void (*destroy)(void *)) {
    *key = FlsAlloc(reinterpret_cast<PFLS_CALLBACK_FUNCTION>(destroy));
    return *key == FLS_OUT_OF_INDEXES ? EAGAIN : 0;
}
int pthread_key_delete(pthread_key_t key) { return FlsFree(key) ? 0 : EINVAL; }
int pthread_setspecific(pthread_key_t key, const void *p) { return FlsSetValue(key, const_cast<void *>(p)) ? 0 : EINVAL; }
void *pthread_getspecific(pthread_key_t key) { return FlsGetValue(key); }
int pthread_attr_init(pthread_attr_t *a) { a->stack_size = 0; return 0; }
int pthread_attr_destroy(pthread_attr_t *) { return 0; }
// std::thread takes the executable's /STACK reserve. The host and CMake target
// use 64 MiB, as required by the guest; smaller requests use that same reserve.
int pthread_attr_setstacksize(pthread_attr_t *a, size_t n) { if (n < 16384 || n > (64u << 20)) return EINVAL; a->stack_size = n; return 0; }
int pthread_create(pthread_t *out, const pthread_attr_t *a, void *(*fn)(void *), void *p) {
    auto *t = new(std::nothrow) MsrThread;
    if (!t) return ENOMEM;
    t->run = fn; t->argument = p;
    if (a && a->stack_size > (64u << 20)) { delete t; return EINVAL; }
    try { t->worker = std::thread(run_thread, t); }
    catch (...) { delete t; return EAGAIN; }
    *out = t; return 0;
}
int pthread_detach(pthread_t t) { if (!t || !t->worker.joinable()) return EINVAL; t->worker.detach(); release(t); return 0; }
int pthread_join(pthread_t t, void **result) {
    if (!t || t == current_thread) return EINVAL;
    if (!t->worker.joinable()) return EINVAL;
    t->worker.join();
    if (result) *result = t->result;
    release(t); return 0;
}
__declspec(noreturn) void pthread_exit(void *result) {
    if (!current_thread) std::terminate();
    throw ThreadExit{result};
}
}
