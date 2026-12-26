// What the user can configure, kept in config.json in the data folder.
#pragma once
#include <filesystem>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/looks.h"

namespace tl {

struct Tool;

// What one control does: the id of an action, and what that action needs to know, if anything.
struct Binding {
    std::string action = "own", value, value2;  // "own": the control keeps its own function
    bool operator==(const Binding &) const = default;
};

struct Dictation {
    // The shortcuts that are not the tool's own, by the tool's id and written as "Ctrl+Shift+D": those of the
    // apps, and those of the tools in a terminal. One of a tool this version does not know is kept.
    std::map<std::string, std::string> apps, terminals;
    // Where to go when no AI app is in front: attention, last or a tool's id. Any other counts as attention.
    std::string where = "attention";
    bool operator==(const Dictation &) const = default;
};

// The shortcut that dictates to that tool, in its app or in a terminal. Empty if it cannot be dictated to there.
std::string shortcutOf(const Dictation &dictation, const Tool &tool, bool inTerminal);
void setShortcut(Dictation &dictation, const std::string &tool, bool inTerminal, const std::string &shortcut);

struct Keys {
    Binding left, middle, right, press, turn;  // press and turn are the dial's
    Dictation dictation;
    bool operator==(const Keys &) const = default;
};

// A choice for the whole keypad. No control does any of it until the user chooses it.
struct Layout {
    std::string_view id;
    const wchar_t *name;
    Keys keys;
};
// The first is the one the window offers.
std::span<const Layout> layouts();
const Layout *findLayout(std::string_view id);  // nullptr if there is none
// The layout whose five actions those are, whatever the shortcuts for dictation; nullptr for the user's own choice.
const Layout *layoutOf(const Keys &keys);

constexpr size_t kLongestText = 2000;  // bytes in one string of the keys: beyond any path or address

// When to tell the user of a chat that waits for them: never, unless its app is in front, or always.
enum class AlertWhen { Off, Away, Always };

struct Config {
    Looks looks;
    int clearMinutes = 2;  // "Finished" and "Failed" are cleared after this long, 1 to 60
    Keys keys;
    AlertWhen alert = AlertWhen::Off;
    bool alertSound = false;
    std::map<std::wstring, Keys> savedLayouts = {};  // five bindings only. Dictation remains shared
    std::wstring selectedLayout = {};
};

constexpr size_t kNameLength = 40, kMaxLayouts = 32;
std::wstring cleanName(std::wstring_view text);
bool validLayoutName(std::wstring_view name);
std::vector<std::wstring> layoutNames(const Config &config);
std::wstring currentLayout(const Config &config);  // empty for unsaved custom bindings
bool useLayout(Config &config, std::wstring_view name);
bool saveLayout(Config &config, const std::wstring &name);

// Never fails for what the file holds: a missing or bad field takes its default, minutes are brought
// into range, an action or tool this version does not know is kept as it is, and a file that is not a JSON
// object is renamed config.damaged.json. If the file can be neither read nor set aside, the defaults are
// returned, problem says so, and saveConfig() refuses that folder for the rest of the run.
Config loadConfig(const std::filesystem::path &folder, std::string *problem = nullptr);
// Throws FileError.
void saveConfig(const std::filesystem::path &folder, const Config &config);

}  // namespace tl
