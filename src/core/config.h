// What the user can configure, kept in config.json in the data folder.
#pragma once
#include <filesystem>
#include <string>

#include "core/looks.h"

namespace tl {

// What one control does: the id of an action, and what that action needs to know, if anything.
struct Binding {
    std::string action = "own", value, value2;  // "own": the control keeps its own function
    bool operator==(const Binding &) const = default;
};

// The shortcut that dictates in each place, written as "Ctrl+Shift+D".
struct Dictation {
    std::string claude = "RightCtrl", codex = "Ctrl+Shift+D", terminal = "Space";
    std::string where = "attention";  // when no AI app is in front: attention, last, claude or codex
    bool operator==(const Dictation &) const = default;
};

struct Keys {
    Binding left, middle, right, press, turn;  // press and turn are the dial's
    Dictation dictation;
    bool operator==(const Keys &) const = default;
};

// What the window offers. No control does any of it until the user chooses it.
Keys suggestedKeys();

constexpr size_t kLongestText = 2000;  // bytes in one string of the keys: beyond any path or address

struct Config {
    Looks looks;
    int clearMinutes = 2;  // "Finished" and "Failed" are cleared after this long, 1 to 60
    Keys keys;
};

// Never fails for what the file holds: a missing or bad field takes its default, minutes are brought
// into range, an action this version does not know is kept as it is, and a file that is not a JSON
// object is renamed config.damaged.json. If the file can be neither read nor set aside, the defaults are
// returned, problem says so, and saveConfig() refuses that folder for the rest of the run.
Config loadConfig(const std::filesystem::path &folder, std::string *problem = nullptr);
// Throws FileError.
void saveConfig(const std::filesystem::path &folder, const Config &config);

}  // namespace tl
