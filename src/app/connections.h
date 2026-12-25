// Connecting the hooks, remembering which files were edited, and starting with Windows.
#pragma once
#include <cstdint>
#include <filesystem>
#include <optional>
#include <map>
#include <string>
#include <utility>

#include "tools/tool.h"

namespace tl {

std::optional<std::wstring> environment(const wchar_t *name);
std::filesystem::path profileFolder();
std::filesystem::path besideThisProgram(const wchar_t *name);

class Connections {
public:
    // autostart is false for a test copy, which must never change what Windows starts. The last three
    // are what a test replaces so that no real settings file can be reached.
    explicit Connections(std::filesystem::path data, bool autostart = false, Env env = environment,
                         std::filesystem::path home = profileFolder(),
                         std::filesystem::path hookExe = besideThisProgram(L"tapalight-hook.exe"));

    std::pair<Link, std::string> linkState(const Tool &tool) const;
    // Whether that tool answers its requests for permission itself, as far as can be told; false if not.
    bool reviewsItself(const Tool &tool) const;
    // Whether, by the own records of a connected tool that asks its user, the hooks have been accepted there. Nothing
    // for any other tool, and if it cannot be told.
    std::optional<bool> accepted(const Tool &tool) const;
    // Both throw SettingsError.
    void connect(const Tool &tool);
    void disconnect(const Tool &tool);
    bool startsWithWindows() const;
    // Does nothing in a test copy. Throws SettingsError.
    void setStartsWithWindows(bool start);

private:
    // connections.json: the settings file each tool was last connected in. Throws FileError.
    std::map<std::string, std::string> load() const;
    std::vector<std::filesystem::path> files(const Tool &tool, const std::map<std::string, std::string> &stored) const;
    // tool.linkState(file), but the file is opened again only if its size or modified time has changed.
    std::pair<Link, std::string> lookAt(const Tool &tool, const std::filesystem::path &file) const;

    std::filesystem::path data_;
    bool autostart_;
    Env env_;
    std::filesystem::path home_, hookExe_;
    struct Seen {
        std::uint64_t size, written;
        Link link;
    };
    mutable std::map<std::filesystem::path, Seen> seen_;
};

}  // namespace tl
