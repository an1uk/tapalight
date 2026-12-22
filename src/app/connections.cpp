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
        auto state = tool.linkState(file);
        if (state.first == Link::Connected) return state;
        if (state.first == Link::Problem && answer.first != Link::Problem) answer = std::move(state);
    }
    return answer;
}

void Connections::connect(const Tool &tool) {
    if (GetFileAttributesW(hookExe_.c_str()) == INVALID_FILE_ATTRIBUTES)
        throw SettingsError(utf8(hookExe_.native()) + " is missing. Reinstall Tapalight.");
    try {
        // Read first: a list that cannot be read must not be replaced by one that has lost entries.
        auto stored = load();
        const fs::path file = settingsFile(tool, env_, home_);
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
    std::optional<std::string> unread;
    try {
        stored = load();
    } catch (const FileError &e) {
        unread = e.what();
    }
    for (const fs::path &file : files(tool, stored)) tool.disconnect(file);
    // A settings file remembered in the list may still hold the hooks.
    if (unread) throw SettingsError(*unread);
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
