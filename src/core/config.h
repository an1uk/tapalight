// What the user can configure, kept in config.json in the data folder.
#pragma once
#include <filesystem>
#include <string>

#include "core/looks.h"

namespace tl {

struct Config {
    Looks looks;
    int clearMinutes = 2;  // "Finished" and "Failed" are cleared after this long, 1 to 60
};

// Never fails for what the file holds: a missing or bad field takes its default, minutes are brought
// into range, and a file that is not a JSON object is renamed config.damaged.json. If the file can be
// neither read nor set aside, the defaults are returned, problem says so, and saveConfig() refuses that
// folder for the rest of the run.
Config loadConfig(const std::filesystem::path &folder, std::string *problem = nullptr);
// Throws FileError.
void saveConfig(const std::filesystem::path &folder, const Config &config);

}  // namespace tl
