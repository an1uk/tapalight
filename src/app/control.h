// How the installer asks a running Tapalight to quit, and the names that keep instances apart. A test
// copy (TAPALIGHT_DATA set) has names of its own, so it never meets the installed app.
#pragma once
#include <filesystem>
#include <functional>
#include <optional>
#include <string>

namespace tl {

// Nothing for the installed app; else "-" and a number made from the test copy's data folder.
std::wstring instanceSuffix(const std::filesystem::path &testData);
std::wstring mutexName(const std::wstring &suffix);
std::wstring pipeName(const std::wstring &suffix);

// Answers one command line at a time, for this Windows user only, on a thread of its own that lives as
// long as the process. replied() is called once each answer has reached the asker or cannot.
void serveControl(std::wstring pipe, std::function<std::string(const std::string &)> handle,
                  std::function<void(const std::string &)> replied);
// The running app's answer, or nothing if none is running.
std::optional<std::string> sendControl(const std::wstring &pipe, const std::string &command);

}  // namespace tl
