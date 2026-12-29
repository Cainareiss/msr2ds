// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "posix.h"
#include <process.h>
#include <fcntl.h>
typedef intptr_t ssize_t;
#define F_OK 0
#define R_OK 4
#define W_OK 2
#define STDIN_FILENO 0
#define STDOUT_FILENO 1
#define STDERR_FILENO 2
#define access _access
#define close _close
#define read _read
#define write _write
#define unlink _unlink
#define getpid _getpid
#define isatty _isatty
#define fileno _fileno
#define dup _dup
#define dup2 _dup2
#define chdir _chdir
#define getcwd _getcwd
#define rmdir _rmdir
#ifdef __cplusplus
extern "C" {
#endif
int usleep(unsigned);
unsigned sleep(unsigned);
int ftruncate(int, int64_t);
#ifdef __cplusplus
}
#endif
