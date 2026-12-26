// A folder of each test's own, and whole small files in it.
#pragma once
#include <windows.h>

#include <atomic>
#include <filesystem>
#include <string>
#include <string_view>

#include "check.h"

namespace tl::test {
// A folder marked unreadable stays protected for the whole process, even after the test removes it.
inline std::atomic<unsigned> tempCount = 0;
}  // namespace tl::test

namespace {

namespace fs = std::filesystem;

// A folder of the test's own under %TEMP%, removed afterwards.
struct TempDir {
    fs::path path;
    TempDir() {
        path = fs::temp_directory_path() /
               (L"tapalight-test-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
                std::to_wstring(++tl::test::tempCount));
        fs::remove_all(path);
        fs::create_directories(path);
    }
    ~TempDir() {
        std::error_code ignored;
        fs::remove_all(path, ignored);
    }
};

inline void put(const fs::path &file, std::string_view text) {
    HANDLE handle = CreateFileW(file.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    REQUIRE(handle != INVALID_HANDLE_VALUE);
    DWORD written = 0;
    WriteFile(handle, text.data(), static_cast<DWORD>(text.size()), &written, nullptr);
    CloseHandle(handle);
    REQUIRE(written == text.size());
}

inline std::string get(const fs::path &file) {
    // The engine's thread may be putting a new file in this one's place at this very moment, and for that
    // moment Windows refuses to open it.
    HANDLE handle = INVALID_HANDLE_VALUE;
    for (int tries = 0; tries < 100 && handle == INVALID_HANDLE_VALUE; tries++) {
        if (tries) Sleep(10);
        handle = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                             OPEN_EXISTING, 0, nullptr);
    }
    REQUIRE(handle != INVALID_HANDLE_VALUE);
    std::string text(65536, '\0');
    DWORD read = 0;
    ReadFile(handle, text.data(), static_cast<DWORD>(text.size()), &read, nullptr);
    CloseHandle(handle);
    text.resize(read);
    return text;
}

}  // namespace
