// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>

// Startup diagnostics deliberately have no WinRT or C++ global constructors.
// Call early_start as the first statement of main, then bind_local_folder as
// soon as ApplicationData::Current().LocalFolder().Path() is available.
namespace msr::uwp::boot_log {
void early_start() noexcept;
bool bind_local_folder(const wchar_t* folder) noexcept;
void write(const char* message) noexcept;
void hresult(const char* operation, long result) noexcept;
void number(const char* name, std::uint64_t value) noexcept;
// Best effort only: loader failure, fail-fast and OS termination can bypass
// application handlers. Installing these does not recover a crashing process.
void install_handlers() noexcept;
void close() noexcept;
}
