// SPDX-License-Identifier: GPL-3.0-or-later
#include "boot_log.h"
#include <windows.h>
#include <fileapifromapp.h>
#include <exception>
#include <cstdlib>

namespace msr::uwp::boot_log {
namespace {
constexpr DWORD PathCapacity = 1024;
constexpr DWORD LineCapacity = 1024;
constexpr DWORD EarlyCapacity = 32768;
// Every object here is constant- or zero-initialized, before CRT constructors.
SRWLOCK lock = SRWLOCK_INIT;
HANDLE file = nullptr;
bool started = false;
bool local_bound = false;
bool handlers_installed = false;
std::terminate_handler previous_terminate = nullptr;
char early[EarlyCapacity]{};
DWORD early_size = 0;
wchar_t current_path[PathCapacity]{};

struct ErrorScope {
    DWORD saved;
    ErrorScope() noexcept : saved(GetLastError()) {}
    ~ErrorScope() noexcept { SetLastError(saved); }
};

struct Line {
    char data[LineCapacity]{};
    DWORD size = 0;
    void text(const char* value) noexcept {
        if (!value) value = "(null)";
        while (*value && size + 3 < LineCapacity) {
            const char c = *value++;
            data[size++] = (c == '\r' || c == '\n') ? ' ' : c;
        }
    }
    void number(std::uint64_t value, bool hex = false) noexcept {
        char digits[32]{}; unsigned n = 0;
        const unsigned base = hex ? 16 : 10;
        do { digits[n++] = "0123456789ABCDEF"[value % base]; value /= base; } while (value && n < sizeof digits);
        if (hex) { text("0x"); while (n < 8) digits[n++] = '0'; }
        while (n && size + 3 < LineCapacity) data[size++] = digits[--n];
    }
    void finish() noexcept { data[size++] = '\r'; data[size++] = '\n'; data[size] = 0; }
};

bool join(wchar_t (&out)[PathCapacity], const wchar_t* directory, const wchar_t* name) noexcept {
    if (!directory || !*directory) return false;
    DWORD n = 0;
    for (; directory[n]; ++n) {
        if (n + 2 >= PathCapacity) return false;
        out[n] = directory[n];
    }
    if (out[n - 1] != L'\\' && out[n - 1] != L'/') out[n++] = L'\\';
    for (DWORD i = 0; name[i]; ++i) {
        if (n + 1 >= PathCapacity) return false;
        out[n++] = name[i];
    }
    out[n] = 0;
    return true;
}
bool same_path(const wchar_t* a, const wchar_t* b) noexcept {
    for (DWORD i = 0; i < PathCapacity; ++i) {
        if (a[i] != b[i]) return false;
        if (!a[i]) return true;
    }
    return false;
}
void debug(const char* text) noexcept { OutputDebugStringA(text); }
void write_file(const char* data, DWORD size) noexcept {
    if (!file) return;
    DWORD offset = 0;
    while (offset < size) {
        DWORD written = 0;
        if (!WriteFile(file, data + offset, size - offset, &written, nullptr) || !written) {
            debug("MSR boot log: WriteFile failed\r\n");
            return;
        }
        offset += written;
    }
    if (!FlushFileBuffers(file)) debug("MSR boot log: FlushFileBuffers failed\r\n");
}
void emit_locked(const Line& line) noexcept {
    debug(line.data);
    // Preserve startup records if GetTempPath is inaccessible or when moving
    // from TempState to LocalState. The file is written even after this fills.
    if (!local_bound && line.size <= EarlyCapacity - early_size) {
        for (DWORD i = 0; i < line.size; ++i) early[early_size + i] = line.data[i];
        early_size += line.size;
    }
    write_file(line.data, line.size);
}
Line prefix() noexcept {
    Line line;
    line.text("tick="); line.number(GetTickCount64());
    line.text(" tid="); line.number(GetCurrentThreadId()); line.text(" ");
    return line;
}
void message_locked(const char* message) noexcept {
    Line line = prefix(); line.text(message); line.finish(); emit_locked(line);
}
HANDLE open_rotated(const wchar_t* folder, const wchar_t* name, const wchar_t* old_name,
                    wchar_t (&path)[PathCapacity]) noexcept {
    wchar_t previous[PathCapacity]{};
    if (!join(path, folder, name) || !join(previous, folder, old_name)) return nullptr;
    // Never truncate an existing boot log unless its previous copy was kept.
    // These two fixed filenames are the only files this logger can mutate.
    WIN32_FILE_ATTRIBUTE_DATA info{};
    if (GetFileAttributesExFromAppW(path, GetFileExInfoStandard, &info)) {
        if (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) return nullptr;
        if (!DeleteFileFromAppW(previous) && GetLastError() != ERROR_FILE_NOT_FOUND) return nullptr;
        if (!MoveFileFromAppW(path, previous)) return nullptr;
    } else if (GetLastError() != ERROR_FILE_NOT_FOUND && GetLastError() != ERROR_PATH_NOT_FOUND) {
        return nullptr;
    }
    CREATEFILE2_EXTENDED_PARAMETERS parameters{};
    parameters.dwSize = sizeof parameters;
    parameters.dwFileAttributes = FILE_ATTRIBUTE_NORMAL;
    const HANDLE created = CreateFile2FromAppW(path, GENERIC_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, CREATE_NEW, &parameters);
    return created == INVALID_HANDLE_VALUE ? nullptr : created;
}
void crash_line(const char* kind, DWORD code) noexcept {
    Line line = prefix(); line.text(kind); line.text(" code="); line.number(code, true); line.finish();
    // Never block on a lock held by the faulting thread or another failing
    // thread. OutputDebugString still reaches an attached debugger in that case.
    if (TryAcquireSRWLockExclusive(&lock)) {
        emit_locked(line);
        ReleaseSRWLockExclusive(&lock);
    } else {
        debug(line.data);
    }
}
LONG WINAPI exception_filter(EXCEPTION_POINTERS* exception) noexcept {
    const DWORD code = exception && exception->ExceptionRecord ? exception->ExceptionRecord->ExceptionCode : 0;
    crash_line("unhandled exception", code);
    return EXCEPTION_CONTINUE_SEARCH;
}
[[noreturn]] void terminate_handler() noexcept {
    crash_line("std::terminate", 0);
    if (previous_terminate) previous_terminate();
    std::abort();
}
}

void early_start() noexcept {
    ErrorScope preserve_error;
    AcquireSRWLockExclusive(&lock);
    if (!started) {
        started = true;
        wchar_t temp[PathCapacity]{};
        const DWORD length = GetTempPathW(PathCapacity, temp);
        if (length && length < PathCapacity) {
            wchar_t folder[PathCapacity]{};
            if (join(folder, temp, L"MSR-UWP-Boot") &&
                (CreateDirectoryFromAppW(folder, nullptr) || GetLastError() == ERROR_ALREADY_EXISTS)) {
                file = open_rotated(folder, L"boot.log", L"boot.previous.log", current_path);
            }
        }
        message_locked("MSR UWP boot diagnostics begin; before WinRT and graphics");
        if (!file) message_locked("temporary log unavailable; buffering until LocalState is bound");
    }
    ReleaseSRWLockExclusive(&lock);
}
bool bind_local_folder(const wchar_t* folder) noexcept {
    ErrorScope preserve_error;
    AcquireSRWLockExclusive(&lock);
    wchar_t path[PathCapacity]{};
    if (!join(path, folder, L"boot.log")) {
        message_locked("LocalState log path is invalid or too long");
        ReleaseSRWLockExclusive(&lock); return false;
    }
    if (file && same_path(path, current_path)) {
        local_bound = true;
        ReleaseSRWLockExclusive(&lock); return true;
    }
    HANDLE next = open_rotated(folder, L"boot.log", L"boot.previous.log", path);
    if (!next) {
        const DWORD error = GetLastError();
        Line line = prefix(); line.text("LocalState boot.log open failed, Win32="); line.number(error); line.finish(); emit_locked(line);
        ReleaseSRWLockExclusive(&lock); return false;
    }
    if (file) CloseHandle(file);
    file = next;
    for (DWORD i = 0; i < PathCapacity; ++i) { current_path[i] = path[i]; if (!path[i]) break; }
    local_bound = true;
    if (early_size) write_file(early, early_size);
    early_size = 0;
    message_locked("persistent LocalState/boot.log ready");
    ReleaseSRWLockExclusive(&lock); return true;
}
void write(const char* message) noexcept {
    ErrorScope preserve_error;
    AcquireSRWLockExclusive(&lock); message_locked(message); ReleaseSRWLockExclusive(&lock);
}
void hresult(const char* operation, long result) noexcept {
    ErrorScope preserve_error;
    Line line = prefix(); line.text(operation); line.text(" HRESULT=");
    line.number(static_cast<std::uint32_t>(result), true); line.finish();
    AcquireSRWLockExclusive(&lock); emit_locked(line); ReleaseSRWLockExclusive(&lock);
}
void number(const char* name, std::uint64_t value) noexcept {
    ErrorScope preserve_error;
    Line line = prefix(); line.text(name); line.text("="); line.number(value); line.finish();
    AcquireSRWLockExclusive(&lock); emit_locked(line); ReleaseSRWLockExclusive(&lock);
}
void install_handlers() noexcept {
    ErrorScope preserve_error;
    AcquireSRWLockExclusive(&lock);
    if (!handlers_installed) {
        SetUnhandledExceptionFilter(exception_filter);
        previous_terminate = std::set_terminate(terminate_handler);
        handlers_installed = true;
        message_locked("best-effort unhandled exception and terminate handlers installed");
    }
    ReleaseSRWLockExclusive(&lock);
}
void close() noexcept {
    ErrorScope preserve_error;
    AcquireSRWLockExclusive(&lock);
    if (file) { FlushFileBuffers(file); CloseHandle(file); file = nullptr; }
    started = false; local_bound = false; early_size = 0; current_path[0] = 0;
    ReleaseSRWLockExclusive(&lock);
}
}
