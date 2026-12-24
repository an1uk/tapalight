#include "app/connections.h"

#include <windows.h>
#include <shlobj.h>

#include <algorithm>

#include "core/files.h"
#include "core/text.h"

namespace tl {
namespace {

namespace fs = std::filesystem;

constexpr const wchar_t *kRunKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", *kRunValue = L"Tapalight";
constexpr const wchar_t *kConnections = L"connections.json";

std::wstring thisProgram() {
    std::wstring path(32768, L'\0');
    path.resize(GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size())));
    return path;
}

}  // namespace

std::optional<std::wstring> environment(const wchar_t *name) {
    std::wstring value(32768, L'\0');
    const DWORD length = GetEnvironmentVariableW(name, value.data(), static_cast<DWORD>(value.size()));
    if (length == 0 || length >= value.size()) return std::nullopt;
    value.resize(length);
    return value;
}

fs::path profileFolder() {
    PWSTR folder = nullptr;
    fs::path path;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Profile, 0, nullptr, &folder))) path = folder;
    CoTaskMemFree(folder);
    return path;
}

fs::path besideThisProgram(const wchar_t *name) { return fs::path(thisProgram()).parent_path() / name; }

Connections::Connections(fs::path data, bool autostart, Env env, fs::path home, fs::path hookExe)
    : data_(std::move(data)),
      autostart_(autostart),
      env_(std::move(env)),
      home_(std::move(home)),
      hookExe_(std::move(hookExe)) {}

std::map<std::string, std::string> Connections::load() const {
    std::map<std::string, std::string> stored;
    const auto text = readFile(data_ / kConnections);
    if (!text) return stored;
    std::string_view json = *text;
    if (json.starts_with("\xEF\xBB\xBF")) json.remove_prefix(3);
    const auto root = parseJson(json);
    if (root && root->kind == Json::Kind::Object)
        for (const auto &[key, value] : root->members)
            if (value.kind == Json::Kind::String) stored[key] = value.text;
    return stored;
}

std::vector<fs::path> Connections::files(const Tool &tool, const std::map<std::string, std::string> &stored) const {
    std::vector<fs::path> all;
    const auto found = stored.find(std::string(tool.storageKey));
    if (found != stored.end() && !found->second.empty()) all.emplace_back(wide(found->second));
    const fs::path standard = settingsFile(tool, env_, home_);
    if (all.empty() || all.front().native() != standard.native()) all.push_back(standard);
    return all;
}

std::pair<Link, std::string> Connections::linkState(const Tool &tool) const {
    std::map<std::string, std::string> stored;
    try {
        stored = load();
    } catch (const FileError &) {
        // The default file is still looked at.
    }
    std::pair<Link, std::string> answer{Link::NotConnected, {}};
    for (const fs::path &file : files(tool, stored)) {
        auto state = lookAt(tool, file);
        if (state.first == Link::Connected) return state;
        if (state.first == Link::Problem && answer.first != Link::Problem) answer = std::move(state);
    }
    return answer;
}

bool Connections::reviewsItself(const Tool &tool) const {
    if (!tool.reviewsItself) return false;
    try {
        for (const fs::path &file : files(tool, load()))
            if (lookAt(tool, file).first == Link::Connected) return tool.reviewsItself(file);
    } catch (const std::exception &) {
        // Not to be told just now: better to show a request too many than to hide one.
    }
    return false;
}

std::optional<bool> Connections::accepted(const Tool &tool) const {
    if (!tool.accepted) return std::nullopt;
    try {
        for (const fs::path &file : files(tool, load()))
            if (lookAt(tool, file).first == Link::Connected) return tool.accepted(file, tool);
    } catch (const std::exception &) {
        // Not to be told just now.
    }
    return std::nullopt;
}

std::pair<Link, std::string> Connections::lookAt(const Tool &tool, const fs::path &file) const {
    // Taken before the read, so that a change made during it is seen the next time. A link has a size and
    // time of its own, not those of the file it leads to, so it is always read.
    WIN32_FILE_ATTRIBUTE_DATA now;
    const bool stamped = GetFileAttributesExW(file.c_str(), GetFileExInfoStandard, &now) &&
                         !(now.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY));
    const auto joined = [](DWORD high, DWORD low) { return static_cast<std::uint64_t>(high) << 32 | low; };
    Seen seen{};
    if (stamped) {
        seen.size = joined(now.nFileSizeHigh, now.nFileSizeLow);
        seen.written = joined(now.ftLastWriteTime.dwHighDateTime, now.ftLastWriteTime.dwLowDateTime);
        const auto before = seen_.find(file);
        if (before != seen_.end() && before->second.size == seen.size && before->second.written == seen.written)
            return {before->second.link, {}};
    }
    auto state = tool.linkState(file);
    // A problem is not kept: it may pass with the file unchanged, as when another program had it open.
    if (stamped && state.first != Link::Problem) {
        seen.link = state.first;
        seen_[file] = seen;
    } else {
        seen_.erase(file);
    }
    return state;
}

void Connections::connect(const Tool &tool) {
    if (GetFileAttributesW(hookExe_.c_str()) == INVALID_FILE_ATTRIBUTES)
        throw SettingsError(utf8(hookExe_.native()) + " is missing. Reinstall Tapalight.");
    try {
        // Read first: a list that cannot be read must not be replaced by one that has lost entries.
        auto stored = load();
        const fs::path file = settingsFile(tool, env_, home_);
        seen_.clear();
        tool.connect(file, tool, hookExe_);
        stored[std::string(tool.storageKey)] = utf8(file.native());
        Json root;
        root.kind = Json::Kind::Object;
        for (const auto &[key, value] : stored) root.members.emplace_back(key, jsonString(value));
        writeFile(data_ / kConnections, writeJson(root, "\n"));
    } catch (const FileError &e) {
        throw SettingsError(e.what());
    }
}

void Connections::disconnect(const Tool &tool) {
    std::map<std::string, std::string> stored;
    std::string failures;
    const auto failed = [&](const char *why) {
        if (!failures.empty()) failures += "\r\n";
        failures += why;
    };
    std::optional<std::string> unread;
    try {
        stored = load();
    } catch (const FileError &e) {
        unread = e.what();
    }
    seen_.clear();
    // Every file, so that one that cannot be edited leaves no hooks in the others.
    for (const fs::path &file : files(tool, stored)) {
        try {
            tool.disconnect(file);
        } catch (const SettingsError &e) {
            failed(e.what());
        }
    }
    // A settings file remembered in the list may still hold the hooks.
    if (unread) failed(unread->c_str());
    if (!failures.empty()) throw SettingsError(failures);
}

bool Connections::startsWithWindows() const {
    return RegGetValueW(HKEY_CURRENT_USER, kRunKey, kRunValue, RRF_RT_ANY, nullptr, nullptr, nullptr) == ERROR_SUCCESS;
}

void Connections::setStartsWithWindows(bool start) {
    if (!autostart_) return;
    HKEY key = nullptr;
    LSTATUS status = RegCreateKeyExW(HKEY_CURRENT_USER, kRunKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr);
    if (status == ERROR_SUCCESS) {
        if (start) {
            const std::wstring command = L"\"" + thisProgram() + L"\"";
            status = RegSetValueExW(key, kRunValue, 0, REG_SZ, reinterpret_cast<const BYTE *>(command.c_str()),
                                    static_cast<DWORD>((command.size() + 1) * sizeof(wchar_t)));
        } else {
            status = RegDeleteValueW(key, kRunValue);
            if (status == ERROR_FILE_NOT_FOUND) status = ERROR_SUCCESS;
        }
        RegCloseKey(key);
    }
    if (status != ERROR_SUCCESS) throw SettingsError("Start with Windows could not be changed.");
}

}  // namespace tl
