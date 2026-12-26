#include "core/config.h"

#include <windows.h>

#include <algorithm>
#include <charconv>
#include <cstdio>
#include <mutex>
#include <set>
#include <string>
#include <string_view>

#include "core/config_0_3.h"
#include "core/files.h"
#include "core/json.h"
#include "core/text.h"
#include "tools/tool.h"

namespace tl {
namespace {

constexpr const wchar_t *kConfig = L"config.json", *kAside = L"config.damaged.json";
constexpr std::pair<const char *, Look Looks::*> kLooks[] = {
    {"Running", &Looks::running}, {"Attention", &Looks::attention}, {"Done", &Looks::done}, {"Failed", &Looks::failed}};
constexpr uint8_t kStatic = kStaticMode, kPulse = kPulseMode;
struct Style {
    const char *name;
    uint8_t mode, sweep;
};
constexpr Style kStyles[] = {{"Solid", kStatic, kNoSweep},
                             {"Pulse", kPulse, kNoSweep},
                             {"Sweep", kPulse, kSweep},
                             {"SweepBack", kPulse, kSweepBack}};
constexpr std::pair<const char *, Binding Keys::*> kBindings[] = {{"Left", &Keys::left},
                                                                  {"Middle", &Keys::middle},
                                                                  {"Right", &Keys::right},
                                                                  {"Press", &Keys::press},
                                                                  {"Turn", &Keys::turn}};
constexpr std::pair<const char *, std::string Binding::*> kBinding[] = {
    {"Action", &Binding::action}, {"Value", &Binding::value}, {"Value2", &Binding::value2}};
constexpr std::pair<const char *, std::string Dictation::*> kWhere[] = {{"Where", &Dictation::where}};
constexpr std::pair<const char *, AlertWhen> kAlerts[] = {
    {"off", AlertWhen::Off}, {"away", AlertWhen::Away}, {"always", AlertWhen::Always}};
constexpr std::pair<const char *, bool> kShortcuts[] = {{"Apps", false}, {"Terminals", true}};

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
    if (const Json *pulse = value.find("Pulse"); pulse && pulse->kind == Json::Kind::Bool) {
        look.mode = pulse->boolean ? kPulse : kStatic;
        look.sweep = kNoSweep;
    }
    // "Style" is of 0.5 and wins; "Pulse" is what 0.4 reads and writes.
    if (const Json *style = value.find("Style"); style && style->kind == Json::Kind::String)
        for (const auto &[name, mode, sweep] : kStyles)
            if (style->text == name) look.mode = mode, look.sweep = sweep;
}

// Each string member that is there and usable; the others keep what they have.
template <class Part, size_t N>
void readStrings(Json &value, Part &part, const std::pair<const char *, std::string Part::*> (&names)[N]) {
    for (const auto &[name, member] : names)
        if (const Json *text = value.find(name);
            text && text->kind == Json::Kind::String && text->text.size() <= kLongestText)
            part.*member = text->text;
}

Json ofKind(Json::Kind kind) {
    Json value;
    value.kind = kind;
    return value;
}

template <class Part, size_t N>
Json writeStrings(const Part &part, const std::pair<const char *, std::string Part::*> (&names)[N]) {
    Json entry = ofKind(Json::Kind::Object);
    for (const auto &[name, member] : names) entry.members.emplace_back(name, jsonString(part.*member));
    return entry;
}

void readShortcuts(Json &value, Dictation &dictation, bool inTerminal) {
    if (value.kind != Json::Kind::Object) return;
    for (const auto &[tool, shortcut] : value.members)
        if (shortcut.kind == Json::Kind::String && shortcut.text.size() <= kLongestText && tool.size() <= kLongestText)
            setShortcut(dictation, tool, inTerminal, shortcut.text);
}

void readDictation(Json &value, Dictation &dictation) {
    readOldDictation(value, dictation);
    for (const auto &[name, inTerminal] : kShortcuts)
        if (Json *shortcuts = value.find(name)) readShortcuts(*shortcuts, dictation, inTerminal);
    readStrings(value, dictation, kWhere);
}

Json writeDictation(const Dictation &dictation) {
    Json entry = ofKind(Json::Kind::Object);
    for (const auto &[name, inTerminal] : kShortcuts) {
        Json shortcuts = ofKind(Json::Kind::Object);
        for (const auto &[tool, shortcut] : inTerminal ? dictation.terminals : dictation.apps)
            shortcuts.members.emplace_back(tool, jsonString(shortcut));
        entry.members.emplace_back(name, std::move(shortcuts));
    }
    entry.members.emplace_back("Where", jsonString(dictation.where));
    return entry;
}

void readBindings(Json &value, Keys &keys) {
    for (const auto &[name, member] : kBindings)
        if (Json *binding = value.find(name)) {
            readStrings(*binding, keys.*member, kBinding);
            renameOldAction(keys.*member);
        }
}

Json writeBindings(const Keys &keys) {
    Json object = ofKind(Json::Kind::Object);
    for (const auto &[name, member] : kBindings)
        object.members.emplace_back(name, writeStrings(keys.*member, kBinding));
    return object;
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

std::string shortcutOf(const Dictation &dictation, const Tool &tool, bool inTerminal) {
    const char *own = ownDictation(tool, inTerminal);
    if (!own) return {};
    const auto &changed = inTerminal ? dictation.terminals : dictation.apps;
    const auto found = changed.find(std::string(tool.hook->id));
    return found == changed.end() ? own : found->second;
}

void setShortcut(Dictation &dictation, const std::string &tool, bool inTerminal, const std::string &shortcut) {
    auto &changed = inTerminal ? dictation.terminals : dictation.apps;
    changed.erase(tool);
    const Tool *known = findTool(tool);
    if (!known || shortcutOf(dictation, *known, inTerminal) != shortcut) changed.emplace(tool, shortcut);
}

std::span<const Layout> layouts() {
    const auto keys = [](const char *left, const char *middle, const char *right, const char *press,
                         const char *turn) {
        Keys all;
        all.left.action = left;
        all.middle.action = middle;
        all.right.action = right;
        all.press.action = press;
        all.turn.action = turn;
        return all;
    };
    static const Layout all[] = {
        {"vibe", L"Vibe coding (recommended)", keys("ai-accept", "ai-dictate", "ai-stop", "ai-attention", "scroll")},
        {"review", L"Review chats", keys("ai-accept", "ai-dictate", "ai-stop", "ai-review", "scroll")},
        {"sessions", L"Sessions and volume", keys("ai-attention", "ai-dictate", "ai-stop", "media-mute", "volume")},
        {"multi", L"Multi-agent", keys("ai-slot-a", "ai-slot-b", "ai-stop", "ai-choose", "scroll")},
        {"own", L"My keypad's own keys", Keys{}},
    };
    return all;
}

const Layout *findLayout(std::string_view id) {
    for (const Layout &layout : layouts())
        if (layout.id == id) return &layout;
    return nullptr;
}

const Layout *layoutOf(const Keys &keys) {
    Keys plain = keys;
    plain.dictation = {};
    for (const Layout &layout : layouts())
        if (layout.keys == plain) return &layout;
    return nullptr;
}

std::wstring cleanName(std::wstring_view text) {
    std::wstring name;
    for (wchar_t c : text) {
        if (c < 0x20 || (c >= 0x7F && c < 0xA0) || c == 0x61C || (c >= 0x200B && c <= 0x200F) ||
            (c >= 0x2028 && c <= 0x202E) || (c >= 0x2060 && c <= 0x206F) || c == 0xFEFF) continue;
        if (!name.empty() || c != L' ') name += c;
    }
    while (!name.empty() && name.back() == L' ') name.pop_back();
    return name;
}

bool validLayoutName(std::wstring_view name) {
    if (name.empty() || name.size() > kNameLength || cleanName(name) != name) return false;
    const auto same = [&](const wchar_t *reserved) {
        return CompareStringOrdinal(name.data(), static_cast<int>(name.size()), reserved, -1, TRUE) == CSTR_EQUAL;
    };
    if (same(L"Custom")) return false;
    for (const Layout &layout : layouts())
        if (same(layout.name)) return false;
    return true;
}

std::vector<std::wstring> layoutNames(const Config &config) {
    std::vector<std::wstring> names;
    for (const Layout &layout : layouts()) names.emplace_back(layout.name);
    for (const auto &[name, keys] : config.savedLayouts) names.push_back(name);
    return names;
}

std::wstring currentLayout(const Config &config) {
    Keys bindings = config.keys;
    bindings.dictation = {};
    const auto saved = config.savedLayouts.find(config.selectedLayout);
    if (saved != config.savedLayouts.end() && saved->second == bindings) return saved->first;
    if (const auto *layout = layoutOf(bindings)) return layout->name;
    return {};
}

bool useLayout(Config &config, std::wstring_view name) {
    const Keys *bindings = nullptr;
    for (const Layout &layout : layouts())
        if (name == layout.name) bindings = &layout.keys;
    if (!bindings) {
        const auto saved = config.savedLayouts.find(std::wstring(name));
        if (saved == config.savedLayouts.end()) return false;
        bindings = &saved->second;
        config.selectedLayout = saved->first;
    } else config.selectedLayout.clear();
    auto dictation = std::move(config.keys.dictation);
    config.keys = *bindings;
    config.keys.dictation = std::move(dictation);
    return true;
}

bool saveLayout(Config &config, const std::wstring &name) {
    if (!validLayoutName(name) ||
        (config.savedLayouts.size() >= kMaxLayouts && !config.savedLayouts.contains(name))) return false;
    Keys bindings = config.keys;
    bindings.dictation = {};
    config.savedLayouts[name] = std::move(bindings);
    config.selectedLayout = name;
    return true;
}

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
    if (Json *keys = root->find("Keys")) {
        readBindings(*keys, config.keys);
        if (Json *dictation = keys->find("Dictation")) readDictation(*dictation, config.keys.dictation);
    }
    if (Json *saved = root->find("Layouts"); saved && saved->kind == Json::Kind::Object)
        for (auto &[key, value] : saved->members) {
            if (config.savedLayouts.size() >= kMaxLayouts) break;
            if (value.kind != Json::Kind::Object || key.size() > kNameLength * 4) continue;
            const auto name = wide(key);
            if (!validLayoutName(name)) continue;
            Keys bindings;
            readBindings(value, bindings);
            config.savedLayouts.emplace(name, std::move(bindings));
        }
    if (const auto *selected = root->find("SelectedLayout"); selected && selected->kind == Json::Kind::String &&
        selected->text.size() <= kNameLength * 4) {
        config.selectedLayout = wide(selected->text);
        if (!config.savedLayouts.contains(config.selectedLayout) || currentLayout(config) != config.selectedLayout)
            config.selectedLayout.clear();
    }
    if (const Json *alert = root->find("Alert"); alert && alert->kind == Json::Kind::String)
        for (const auto &[name, when] : kAlerts)
            if (alert->text == name) config.alert = when;
    if (const Json *sound = root->find("AlertSound"); sound && sound->kind == Json::Kind::Bool)
        config.alertSound = sound->boolean;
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
        Json style = ofKind(Json::Kind::String);
        colour.text = rgb;
        pulse.boolean = look.mode == kPulse;  // a sweep too, which is how 0.4 then shows it
        for (const auto &[name, mode, sweep] : kStyles)
            if (look.mode == mode && look.sweep == sweep) style.text = name;
        entry.members = {{"Colour", colour}, {"Pulse", pulse}, {"Style", style}};
        looks.members.emplace_back(name, std::move(entry));
    }
    Json keys = writeBindings(config.keys);
    keys.members.emplace_back("Dictation", writeDictation(config.keys.dictation));
    Json minutes = ofKind(Json::Kind::Number), root = ofKind(Json::Kind::Object);
    minutes.text = std::to_string(config.clearMinutes);
    Json alert, sound = ofKind(Json::Kind::Bool);
    for (const auto &[name, when] : kAlerts)
        if (when == config.alert) alert = jsonString(name);
    sound.boolean = config.alertSound;
    root.members = {{"ClearMinutes", minutes},
                    {"Looks", std::move(looks)},
                    {"Keys", std::move(keys)},
                    {"Alert", std::move(alert)},
                    {"AlertSound", sound}};
    if (!config.savedLayouts.empty()) {
        Json saved = ofKind(Json::Kind::Object);
        for (const auto &[name, bindings] : config.savedLayouts)
            saved.members.emplace_back(utf8(name), writeBindings(bindings));
        root.members.emplace_back("Layouts", std::move(saved));
        if (config.savedLayouts.contains(config.selectedLayout) && currentLayout(config) == config.selectedLayout)
            root.members.emplace_back("SelectedLayout", jsonString(utf8(config.selectedLayout)));
    }
    writeFile(folder / kConfig, writeJson(root, "\n"));
}

}  // namespace tl
