#include "core/files.h"

#include <windows.h>

#include "core/text.h"

namespace tl {

namespace fs = std::filesystem;

[[noreturn]] void cannot(const char *what, const fs::path &file) {
    throw FileError(std::string("Cannot ") + what + " " + utf8(file.native()));
}

// Nothing if there is no such file.
std::optional<std::string> readFile(const fs::path &file) {
    HANDLE handle = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr,
                                OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        const DWORD error = GetLastError();
        if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND) return std::nullopt;
        cannot("read", file);
    }
    std::string text;
    char buffer[4096];
    DWORD count = 0;
    BOOL ok;
    while ((ok = ReadFile(handle, buffer, sizeof buffer, &count, nullptr)) && count > 0) text.append(buffer, count);
    CloseHandle(handle);
    if (!ok) cannot("read", file);
    return text;
}

// Replaces the file as a whole, and returns only when the new contents are on the disk.
void writeFile(const fs::path &file, const std::string &text) {
    std::error_code error;
    fs::create_directories(file.parent_path(), error);
    if (error) cannot("write", file);
    fs::path temp = file;
    temp += L".tmp";
    HANDLE handle = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) cannot("write", file);
    DWORD written = 0;
    bool ok = WriteFile(handle, text.data(), static_cast<DWORD>(text.size()), &written, nullptr) &&
              written == text.size() && FlushFileBuffers(handle);
    ok = CloseHandle(handle) && ok;
    ok = ok && MoveFileExW(temp.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
    if (!ok) {
        DeleteFileW(temp.c_str());
        cannot("write", file);
    }
}

}  // namespace tl
