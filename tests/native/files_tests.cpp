// Replacing a whole file while another program has it open.
#include <windows.h>

#include <thread>

#include "check.h"
#include "core/files.h"
#include "temp.h"

using namespace tl;

namespace {

// As a scanner or a backup does: reading, and not letting the file be replaced.
HANDLE hold(const fs::path &file) {
    return CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
}

}  // namespace

TEST(a_file_held_briefly_by_another_program_is_still_replaced) {
    TempDir dir;
    put(dir.path / L"f", "old");
    const HANDLE held = hold(dir.path / L"f");
    REQUIRE(held != INVALID_HANDLE_VALUE);
    std::thread release([held] {
        Sleep(300);
        CloseHandle(held);
    });
    try {
        writeFile(dir.path / L"f", "new");
    } catch (const FileError &e) {
        tl::test::fail(__FILE__, __LINE__, e.what());
    }
    release.join();
    CHECK(get(dir.path / L"f") == "new");
}

TEST(a_file_held_throughout_is_given_up_after_about_a_second) {
    TempDir dir;
    put(dir.path / L"f", "old");
    const HANDLE held = hold(dir.path / L"f");
    REQUIRE(held != INVALID_HANDLE_VALUE);
    const ULONGLONG from = GetTickCount64();
    CHECK_THROWS(writeFile(dir.path / L"f", "new"), FileError);
    const ULONGLONG took = GetTickCount64() - from;
    CHECK(took >= 700 && took < 2500);
    CloseHandle(held);
    CHECK(get(dir.path / L"f") == "old");
    CHECK(!fs::exists(dir.path / L"f.tmp"));
}
