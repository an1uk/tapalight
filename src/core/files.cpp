#include "core/files.h"

#include <windows.h>

#include "core/text.h"

namespace tl {

namespace fs = std::filesystem;

[[noreturn]] void cannot(const char *what, const fs::path &file) {
    throw FileError(std::string("Cannot ") + what + " " + utf8(file.native()));
}

// Nothing if there is no such file.
std::optional<std::string> readFile(const fs::path &file, bool shareWrite) {
    const DWORD share = FILE_SHARE_READ | FILE_SHARE_DELETE | (shareWrite ? FILE_SHARE_WRITE : 0);
    HANDLE handle = CreateFileW(file.c_str(), GENERIC_READ, share, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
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

namespace {

// A scanner, indexer or backup that has the old file open makes the replace fail for a moment, so it is
// tried for about a second.
bool replace(const fs::path &temp, const fs::path &file) {
    for (const DWORD pause : {50, 100, 150, 200, 250, 250, 0}) {
        if (MoveFileExW(temp.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return true;
        const DWORD error = GetLastError();
        if (error != ERROR_ACCESS_DENIED && error != ERROR_SHARING_VIOLATION) break;
        if (pause) Sleep(pause);
    }
    return false;
}

}  // namespace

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
    ok = ok && replace(temp, file);
    if (!ok) {
        DeleteFileW(temp.c_str());
        cannot("write", file);
    }
}

// Copies a damaged file to a name not yet taken, so that replacing it loses nothing. The file itself
// stays where it is until its replacement is complete.
bool appendLine(const std::filesystem::path &file, const std::string &line) {
    const HANDLE handle = CreateFileW(file.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                                      OPEN_ALWAYS, 0, nullptr);
    if (handle == INVALID_HANDLE_VALUE) return false;
    const std::string text = line + "\r\n";
    DWORD written = 0;
    WriteFile(handle, text.data(), static_cast<DWORD>(text.size()), &written, nullptr);
    CloseHandle(handle);
    return true;
}

void keepCopy(const fs::path &file, const std::string &text) {
    for (int n = 1; n <= 1000; n++) {
        fs::path aside = file;
        aside += L".damaged-" + std::to_wstring(n);
        HANDLE handle = CreateFileW(aside.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (handle == INVALID_HANDLE_VALUE) {
            if (GetLastError() != ERROR_FILE_EXISTS) break;
            if (readFile(aside) == text) return;  // kept by an earlier try
            continue;
        }
        DWORD written = 0;
        bool ok = WriteFile(handle, text.data(), static_cast<DWORD>(text.size()), &written, nullptr) &&
                  written == text.size() && FlushFileBuffers(handle);
        ok = CloseHandle(handle) && ok;
        if (ok) return;
        DeleteFileW(aside.c_str());
        break;
    }
    cannot("set aside", file);
}

}  // namespace tl
