// Whole small files of the data folder, read and replaced safely.
#pragma once
#include <filesystem>
#include <optional>
#include <stdexcept>
#include <string>

namespace tl {

// A file could not be read or written just now.
struct FileError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

// A file of the user's own records was read but cannot be trusted.
struct Damaged : std::runtime_error {
    using std::runtime_error::runtime_error;
};

[[noreturn]] void cannot(const char *what, const std::filesystem::path &file);
// Nothing if there is no such file. Throws FileError. With shareWrite others may write the file
// meanwhile, and what is read may then be half of a change.
std::optional<std::string> readFile(const std::filesystem::path &file, bool shareWrite = false);
// Replaces the file as a whole, making its folder if need be, and returns only when the new contents
// are on the disk. Throws FileError.
void writeFile(const std::filesystem::path &file, const std::string &text);
// Adds a line at the end, for what --simulate would have done. False if it could not.
bool appendLine(const std::filesystem::path &file, const std::string &line);
// Copies a damaged file, whose contents are text, to a name not yet taken. Throws FileError.
void keepCopy(const std::filesystem::path &file, const std::string &text);

}  // namespace tl
