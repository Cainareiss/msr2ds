// SPDX-License-Identifier: GPL-3.0-or-later
#include "dirent.h"
#include <windows.h>
#include <string>
#include <new>
#include <cerrno>
struct MsrDirectory { HANDLE find{INVALID_HANDLE_VALUE}; WIN32_FIND_DATAW data{}; dirent entry{}; bool first{true}; };
extern "C" DIR *opendir(const char *path) {
    if (!path) { errno = EINVAL; return nullptr; }
    int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, nullptr, 0);
    if (!count) { errno = EINVAL; return nullptr; }
    std::wstring pattern(size_t(count), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, path, -1, pattern.data(), count); pattern.pop_back();
    if (!pattern.empty() && pattern.back() != L'/' && pattern.back() != L'\\') pattern += L'\\';
    pattern += L'*';
    auto *d = new(std::nothrow) MsrDirectory;
    if (!d) { errno = ENOMEM; return nullptr; }
    d->find = FindFirstFileExW(pattern.c_str(), FindExInfoBasic, &d->data, FindExSearchNameMatch, nullptr, 0);
    if (d->find == INVALID_HANDLE_VALUE) { delete d; errno = ENOENT; return nullptr; }
    return d;
}
extern "C" dirent *readdir(DIR *d) {
    if (!d) { errno = EBADF; return nullptr; }
    if (!d->first && !FindNextFileW(d->find, &d->data)) return nullptr;
    d->first = false;
    if (!WideCharToMultiByte(CP_UTF8, 0, d->data.cFileName, -1, d->entry.d_name, sizeof d->entry.d_name, nullptr, nullptr)) { errno = ENAMETOOLONG; return nullptr; }
    d->entry.d_type = d->data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY ? DT_DIR : DT_REG;
    return &d->entry;
}
extern "C" int closedir(DIR *d) { if (!d) { errno = EBADF; return -1; } FindClose(d->find); delete d; return 0; }
