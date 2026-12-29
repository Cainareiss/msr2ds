// Synchronous, sandbox-local runtime logging. Desktop pipe/process probes are excluded.
#include "../native/runtime/log.h"
#ifdef MSR_PICA_DX12
#include "pica_batch.h"
#include "pica_device.h"
#endif
#include <winrt/base.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <string>
#include <vector>
#include <algorithm>

static std::string session_path, session_suffix;
extern "C" void log_name_suffix(const char *suffix) { session_suffix = suffix ? suffix : ""; }
extern "C" const char *log_path(void) { return session_path.c_str(); }
extern "C" int log_start(const char *directory) {
    if (!directory || !*directory || !session_path.empty()) return -1;
    try {
        auto dir = std::filesystem::path(winrt::to_hstring(directory).c_str());
        std::filesystem::create_directories(dir);
        const auto now = std::time(nullptr); std::tm local{}; localtime_s(&local, &now);
        char name[96]; std::strftime(name, sizeof name, "runtime-%Y%m%d-%H%M%S", &local);
        auto path = dir / winrt::to_hstring(std::string(name) + session_suffix + ".log").c_str();
        FILE *stream = nullptr;
        if (_wfreopen_s(&stream, path.c_str(), L"w", stderr) || !stream) return -1;
        setvbuf(stderr, nullptr, _IONBF, 0);
        session_path = winrt::to_string(path.wstring());
        // Restrict retention to runtime logs owned by this implementation.
        std::vector<std::filesystem::path> logs;
        for (const auto &entry : std::filesystem::directory_iterator(dir)) {
            const auto file = entry.path().filename().wstring();
            if (entry.is_regular_file() && file.rfind(L"runtime-", 0) == 0 && entry.path().extension() == L".log") logs.push_back(entry.path());
        }
        std::sort(logs.begin(), logs.end());
        for (size_t i = 0; i + 10 < logs.size(); ++i) {
            if (logs[i] != path) { std::error_code ec; std::filesystem::remove(logs[i], ec); }
        }
        return 0;
    } catch (...) { return -1; }
}
extern "C" void log_start_lines(void) {
    const char *pica = "CPU";
#ifdef MSR_PICA_DX12
    pica = msr_pica_available() ? "D3D12 compute device attached, CPU fallback enabled"
                                : "CPU, awaiting D3D12 device";
#endif
    std::fprintf(stderr, "MSR packaged UWP runtime, D3D12 host, XAudio2\nPICA: %s\nlog: %s\n", pica, log_path());
}
extern "C" void log_drive(const char *, char *out, size_t n) { if (out && n) std::snprintf(out, n, "UWP application storage"); }
extern "C" void log_tick(void) { std::fflush(stderr); }
extern "C" void log_crash_sync(void) { std::fflush(stderr); }
extern "C" void log_finish(const char *how) {
#ifdef MSR_PICA_DX12
    msr_pica_log_stats();
#endif
    std::fprintf(stderr, "exit: %s\n", how ? how : "unknown");
    std::fflush(stderr);
}
extern "C" char *log_read_text(const char *path) {
    if (!path) return nullptr;
    FILE *f = nullptr;
    try { f = _wfopen(winrt::to_hstring(path).c_str(), L"rb"); } catch (...) { return nullptr; }
    if (!f) return nullptr;
    if (std::fseek(f, 0, SEEK_END)) { std::fclose(f); return nullptr; }
    const long length = std::ftell(f);
    if (length < 0 || length > 1024 * 1024 || std::fseek(f, 0, SEEK_SET)) { std::fclose(f); return nullptr; }
    char *text = static_cast<char *>(std::malloc(static_cast<size_t>(length) + 1));
    if (!text) { std::fclose(f); return nullptr; }
    const size_t got = std::fread(text, 1, static_cast<size_t>(length), f); std::fclose(f);
    if (got != static_cast<size_t>(length)) { std::free(text); return nullptr; }
    text[got] = 0; return text;
}
extern "C" void log_settings_file(const char *path) {
    if (char *text = log_read_text(path)) { std::fprintf(stderr, "settings:\n%s\n", text); std::free(text); }
}
extern "C" void log_settings_changes(const char *before, const char *after) {
    if (after && (!before || std::strcmp(before, after))) std::fprintf(stderr, "settings changed:\n%s\n", after);
}
