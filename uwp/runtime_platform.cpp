#include "runtime_platform.h"
#include <windows.h>
#include <fileapifromapp.h>
#include <winrt/Windows.System.h>
#include <string>
#include <thread>

extern "C" int msr_platform_cpu_threads(void) {
    const unsigned count = std::thread::hardware_concurrency();
    return count ? static_cast<int>(count) : 1;
}

extern "C" uint64_t msr_platform_memory_limit(void) {
    try { return winrt::Windows::System::MemoryManager::AppMemoryUsageLimit(); }
    catch (...) { return 0; }
}
extern "C" uint64_t msr_platform_memory_used(void) {
    try { return winrt::Windows::System::MemoryManager::AppMemoryUsage(); }
    catch (...) { return 0; }
}
extern "C" int msr_platform_replace_file(const char *temporary, const char *destination) {
    if (!temporary || !destination) return -1;
    try {
        const auto src = winrt::to_hstring(temporary), dst = winrt::to_hstring(destination);
        if (ReplaceFileFromAppW(dst.c_str(), src.c_str(), nullptr, 0, nullptr, nullptr)) return 0;
        // A new save has no destination to replace. Never delete the old save on failure.
        if (GetLastError() == ERROR_FILE_NOT_FOUND && MoveFileFromAppW(src.c_str(), dst.c_str())) return 0;
    } catch (...) {}
    return -1;
}
