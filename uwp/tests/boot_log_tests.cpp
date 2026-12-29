// SPDX-License-Identifier: GPL-3.0-or-later
#include "../boot_log.h"
#include <windows.h>
#include <fileapifromapp.h>
#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

namespace boot = msr::uwp::boot_log;
namespace fs = std::filesystem;
static std::string read(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}
int wmain(int argc, wchar_t** argv) {
    // Deliberately before any WinRT initialization (the harness doesn't link it).
    boot::early_start();
    boot::install_handlers();
    if (argc == 3) {
        const fs::path directory(argv[2]);
        assert(boot::bind_local_folder(directory.c_str()));
        if (std::wstring(argv[1]) == L"--terminate") {
            boot::write("before forced terminate");
            std::terminate();
        }
        if (std::wstring(argv[1]) == L"--exception") {
            DWORD previous = 0;
            SetThreadErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX, &previous);
            boot::write("before forced exception");
            RaiseException(0xE0421001, EXCEPTION_NONCONTINUABLE, 0, nullptr);
            return 99;
        }
        return 98;
    }
    assert(argc == 2);
    const fs::path directory(argv[1]);
    assert(fs::is_directory(directory));
    boot::early_start(); // Idempotent, no truncation/rotation within one boot.
    boot::write("early-before-localstate");
    assert(!boot::bind_local_folder(nullptr));
    assert(boot::bind_local_folder(directory.c_str()));
    boot::hresult("synthetic device failure", static_cast<long>(0x887A0005u));
    SetLastError(0x12345);
    boot::number("output-width", 1920);
    assert(GetLastError() == 0x12345);
    boot::write("one\nrecord\rper call");
    std::vector<std::thread> workers;
    for (unsigned t = 0; t < 4; ++t) workers.emplace_back([t] {
        for (unsigned i = 0; i < 25; ++i) boot::number("worker-record", t * 25 + i);
    });
    for (auto& worker : workers) worker.join();
    assert(boot::bind_local_folder(directory.c_str()));
    assert(!boot::bind_local_folder((directory / L"missing" / L"nested").c_str()));
    boot::write("after failed bind, original file remains writable");
    // Reads while the writer is open prove data reached the file before close.
    auto text = read(directory / L"boot.log");
    assert(text.find("early-before-localstate") != std::string::npos);
    assert(text.find("HRESULT=0x887A0005") != std::string::npos);
    assert(text.find("output-width=1920") != std::string::npos);
    assert(text.find("one record per call") != std::string::npos);
    assert(text.find("after failed bind") != std::string::npos);
    size_t count = 0, at = 0;
    while ((at = text.find("worker-record=", at)) != std::string::npos) { ++count; ++at; }
    assert(count == 100);
    assert(!fs::exists(directory / L"boot.previous.log"));
    boot::close();
    boot::early_start();
    boot::write("second boot");
    assert(boot::bind_local_folder(directory.c_str()));
    boot::close();
    const auto previous = read(directory / L"boot.previous.log");
    const auto current = read(directory / L"boot.log");
    assert(previous == text);
    assert(current.find("second boot") != std::string::npos);
    assert(current.find("early-before-localstate") == std::string::npos);
    std::cout << "PASS boot log early buffering, durable writes, HRESULT, concurrency, failed-bind recovery and rotation\n";
    return 0;
}
