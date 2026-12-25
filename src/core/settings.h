// Adds and removes Tapalight's entries in a tool's JSON settings file. Anything unexpected leaves the
// file untouched, and every change keeps a backup beside it.
// A fuzz target built on Linux includes this header: it must reach no Windows header.
#pragma once
#include <filesystem>
#include <functional>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "core/json.h"

namespace tl {

struct Tool;

// A settings file could not be read or changed. The file is as it was.
struct SettingsError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

enum class Link { Connected, NotConnected, Problem };

// The value of an environment variable, or nothing.
using Env = std::function<std::optional<std::wstring>(const wchar_t *)>;

// Replaces any entries of ours with the tool's entry for each of its events. Throws SettingsError.
void connectHooks(const std::filesystem::path &file, const Tool &tool, const std::filesystem::path &hookExe);
// Takes out our entries, if the file holds any. Throws SettingsError.
void disconnectHooks(const std::filesystem::path &file);
// Never throws, short of running out of memory. The text is that of the problem.
std::pair<Link, std::string> linkState(const std::filesystem::path &file);
// Where an entry of ours stands in a settings file: in which group of its event's list, and where in the group.
struct HookPlace {
    std::string event;
    size_t group, hook;
};
// Every entry of ours in the file, in its order. None if there is no file. Throws SettingsError.
std::vector<HookPlace> ourHooks(const std::filesystem::path &file);
std::filesystem::path settingsFile(const Tool &tool, const Env &env, const std::filesystem::path &home);

// Reads the file, lets `change` alter it, and if that returns true replaces it. Throws SettingsError.
// Public so that a test can change the file between the read and the replace.
void editSettings(const std::filesystem::path &file, const std::function<bool(Json &)> &change);

// Names the backups: the local time as yyyyMMdd-HHmmssfff. A test holds it still to make names collide.
extern std::string (*backupStamp)();

}  // namespace tl
