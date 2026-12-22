#include "core/config.h"

#include <windows.h>

#include <algorithm>
#include <charconv>
#include <cstdio>
#include <mutex>
#include <set>
#include <string>
#include <string_view>

#include "core/files.h"
#include "core/json.h"
#include "core/text.h"

namespace tl {
namespace {

constexpr const wchar_t *kConfig = L"config.json", *kAside = L"config.damaged.json";
constexpr std::pair<const char *, Look Looks::*> kLooks[] = {
    {"Running", &Looks::running}, {"Attention", &Looks::attention}, {"Done", &Looks::done}, {"Failed", &Looks::failed}};
constexpr uint8_t kStatic = 0x00, kPulse = 0x02;

void readMinutes(const Json &value, int &minutes) {
    if (value.kind != Json::Kind::Number) return;
    const char *end = value.text.data() + value.text.size();
    long long number = 0;
    const auto [at, error] = std::from_chars(value.text.data(), end, number);
    if (at != end) return;  // not a whole number
    if (error == std::errc::result_out_of_range) number = value.text.front() == '-' ? 1 : 60;
    minutes = static_cast<int>(std::clamp(number, 1LL, 60LL));
}

void readLook(Json &value, Look &look) {
    if (const Json *colour = value.find("Colour");
        colour && colour->kind == Json::Kind::String && colour->text.size() == 6) {
        const char *end = colour->text.data() + 6;
        uint32_t rgb = 0;
        const auto [at, error] = std::from_chars(colour->text.data(), end, rgb, 16);
        if (at == end && error == std::errc{}) {
            look.r = static_cast<uint8_t>(rgb >> 16);
            look.g = static_cast<uint8_t>(rgb >> 8);
            look.b = static_cast<uint8_t>(rgb);
        }
    }
    if (const Json *pulse = value.find("Pulse"); pulse && pulse->kind == Json::Kind::Bool)
        look.mode = pulse->boolean ? kPulse : kStatic;
}

Json ofKind(Json::Kind kind) {
    Json value;
    value.kind = kind;
    return value;
}

// Folders whose config.json was never read and is still in place: saving there would destroy it.
std::mutex unreadMutex;
std::set<std::wstring> unreadFolders;

void keepUnread(const std::filesystem::path &folder, std::string *problem) {
    {
        const std::lock_guard lock(unreadMutex);
        unreadFolders.insert(folder.native());
    }
    if (problem)
        *problem = utf8((folder / kConfig).native()) +
                   " could not be read, so the default lights are used. Changes made now are not kept; "
                   "restart Tapalight to try again.";
}

}  // namespace

Config loadConfig(const std::filesystem::path &folder, std::string *problem) {
    Config config;
    const auto file = folder / kConfig;
    std::optional<std::string> text;
    try {
        text = readFile(file);
    } catch (const FileError &) {
        keepUnread(folder, problem);  // it may well be sound, so it is left where it is
        return config;
    }
    if (!text) return config;

    std::string_view json = *text;
    if (json.starts_with("\xEF\xBB\xBF")) json.remove_prefix(3);  // some editors put one there
    auto root = parseJson(json);
    if (!root || root->kind != Json::Kind::Object) {
        // If it cannot be moved it stays, and the defaults are used all the same.
        if (!MoveFileExW(file.c_str(), (folder / kAside).c_str(), MOVEFILE_REPLACE_EXISTING))
            keepUnread(folder, problem);
        return config;
    }
    if (const Json *minutes = root->find("ClearMinutes")) readMinutes(*minutes, config.clearMinutes);
    if (Json *looks = root->find("Looks"))
        for (const auto &[name, member] : kLooks)
            if (Json *look = looks->find(name)) readLook(*look, config.looks.*member);
    return config;
}

void saveConfig(const std::filesystem::path &folder, const Config &config) {
    {
        const std::lock_guard lock(unreadMutex);
        if (unreadFolders.contains(folder.native())) cannot("replace the unread", folder / kConfig);
    }
    Json looks = ofKind(Json::Kind::Object);
    for (const auto &[name, member] : kLooks) {
        const Look &look = config.looks.*member;
        char rgb[7];
        std::snprintf(rgb, sizeof rgb, "%02X%02X%02X", look.r, look.g, look.b);
        Json colour = ofKind(Json::Kind::String), pulse = ofKind(Json::Kind::Bool), entry = ofKind(Json::Kind::Object);
        colour.text = rgb;
        pulse.boolean = look.mode == kPulse;
        entry.members = {{"Colour", colour}, {"Pulse", pulse}};
        looks.members.emplace_back(name, std::move(entry));
    }
    Json minutes = ofKind(Json::Kind::Number), root = ofKind(Json::Kind::Object);
    minutes.text = std::to_string(config.clearMinutes);
    root.members = {{"ClearMinutes", minutes}, {"Looks", std::move(looks)}};
    writeFile(folder / kConfig, writeJson(root, "\n"));
}

}  // namespace tl
