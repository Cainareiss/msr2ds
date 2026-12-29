// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <time.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#ifdef __cplusplus
#include <cstdlib>
#endif
#include <sys/stat.h>
#include <sys/types.h>
#include <io.h>
#include <direct.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef int clockid_t;
typedef int64_t msr_off_t;
#define CLOCK_REALTIME 0
#define CLOCK_MONOTONIC 1
#define CLOCK_THREAD_CPUTIME_ID 3
#define TIMER_ABSTIME 1
int clock_gettime(clockid_t, struct timespec *);
int nanosleep(const struct timespec *, struct timespec *);
int clock_nanosleep(clockid_t, int, const struct timespec *, struct timespec *);
int sched_yield(void);
int setenv(const char *, const char *, int);
int unsetenv(const char *);
int msr_uwp_mkdir(const char *, int);
char *msr_uwp_getenv(const char *);
int msr_uwp_putenv_s(const char *, const char *);
int msr_uwp_putenv(const char *);
#ifdef __cplusplus
}
#endif
#define mkdir(path, mode) msr_uwp_mkdir(path, mode)
#define fseeko _fseeki64
#define ftello _ftelli64
#define off_t msr_off_t
#define stat _stat64
#define fstat _fstat64
#define strcasecmp _stricmp
#define strncasecmp _strnicmp
#define strdup _strdup
#define getenv msr_uwp_getenv
#define _putenv_s msr_uwp_putenv_s
#define putenv msr_uwp_putenv
#define _putenv msr_uwp_putenv
#ifndef S_ISDIR
#define S_ISDIR(m) (((m) & _S_IFMT) == _S_IFDIR)
#define S_ISREG(m) (((m) & _S_IFMT) == _S_IFREG)
#endif
