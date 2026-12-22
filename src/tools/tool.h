// One AI tool as the app sees it. Each tool fills one of these in its own file.
#pragma once
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>

#include "core/json.h"
#include "core/settings.h"
#include "core/status.h"
#include "tools/hook_tool.h"

namespace tl {

struct Tool {
    const HookTool *hook;
    const wchar_t *name;          // as shown
    std::string_view storageKey;  // its key in connections.json
    // The settings file is `file` in the folder the variable names, or else in `folder` in the profile.
    const wchar_t *variable, *folder, *file;
    std::span<const std::string_view> events;
    Json (*entry)(const std::wstring &hookExe);  // the hook object written for each event; may throw SettingsError
    void (*translate)(Event &);
    const wchar_t *cannotReport, *connectedNote;
    // A tool whose settings are not a JSON file of hooks replaces these three.
    void (*connect)(const std::filesystem::path &file, const Tool &tool,
                    const std::filesystem::path &hookExe) = connectHooks;
    void (*disconnect)(const std::filesystem::path &file) = disconnectHooks;
    std::pair<Link, std::string> (*linkState)(const std::filesystem::path &file) = tl::linkState;
};

std::span<const Tool *const> allTools();
const Tool *findTool(std::string_view id);  // nullptr if there is none
// A hook's message as the status rules are to see it: parsed, then translated by its tool.
std::optional<Event> readEvent(std::string_view datagram);

inline Json jsonString(std::string text) {
    Json json;
    json.kind = Json::Kind::String;
    json.text = std::move(text);
    return json;
}

inline Json jsonNumber(std::string text) {
    Json json = jsonString(std::move(text));
    json.kind = Json::Kind::Number;
    return json;
}

}  // namespace tl
