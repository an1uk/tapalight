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

// How an app listens: while its shortcut is held, or from one tap to the next.
enum class Listening { Held, Tapped };

// A tool's desktop app. Whatever is nullptr it does not have, and is not offered.
struct AiApp {
    const wchar_t *name;                           // as shown; the app may be called otherwise than the tool
    std::span<const std::wstring_view> programs;   // the file names of what it runs as, in lower case
    const wchar_t *startId = nullptr;              // its name in shell:AppsFolder
    const char *dictation = nullptr;               // its shortcut for that, unless the user has changed it there
    Listening listening = Listening::Held;
    bool realKeyOnly = false;                      // it ignores that shortcut from a program: the keypad must send it
    const wchar_t *dictationNote = nullptr;        // a sentence: what the user must see to in the app
    const char *modeKey = nullptr;                 // its shortcut that goes to the next mode, as planning or asking
    // Links to a session that waits for the user, to a new one, and to any one, whose id is added at the end.
    // The last needs the id whole: see HookTool.
    const char *waitingLink = nullptr, *newLink = nullptr, *sessionLink = nullptr;
    const char *hostLink = nullptr;  // to any one, by the app's own id for it: see HookTool::hostVariable
};

struct Tool {
    const HookTool *hook;
    const wchar_t *name;          // as shown
    std::string_view storageKey;  // its key in connections.json
    // The settings file is `file` in the folder the variable names, or else in `folder` in the profile.
    const wchar_t *variable, *folder, *file;
    std::span<const std::string_view> events;
    // The hook object written for that event; may throw SettingsError.
    Json (*entry)(const std::wstring &hookExe, std::string_view event);
    void (*translate)(Event &);
    const wchar_t *cannotReport, *connectedNote;
    bool shellCommand = false;  // the command of its entry is a line for a shell, with the tool's id at the end
    const AiApp *app = nullptr;
    // A tool that runs our hooks only once its user has accepted them there says here whether, by its own
    // records, it has: `file` is the settings file the hooks are in. May throw. nullptr: it asks nobody.
    bool (*accepted)(const std::filesystem::path &file, const Tool &tool) = nullptr;
    const wchar_t *acceptNote = nullptr;    // a short line: what the user is to do there
    const wchar_t *acceptedNote = nullptr;  // in place of connectedNote if there is nothing left to accept
    const char *terminalDictation = nullptr;  // the key it listens to in a terminal, while that is held
    const wchar_t *terminalNote = nullptr;    // as dictationNote
    const char *modeKey = nullptr;            // the key that goes to its next mode in a terminal
    // Whether the tool is set to answer its requests for permission itself, by what stands beside its settings file.
    // nullptr if it never does. May throw FileError.
    bool (*reviewsItself)(const std::filesystem::path &file) = nullptr;
    // A tool whose settings are not a JSON file of hooks replaces these three.
    void (*connect)(const std::filesystem::path &file, const Tool &tool,
                    const std::filesystem::path &hookExe) = connectHooks;
    void (*disconnect)(const std::filesystem::path &file) = disconnectHooks;
    std::pair<Link, std::string> (*linkState)(const std::filesystem::path &file) = tl::linkState;
};

extern std::span<const Tool *const> (*allTools)();  // a test puts other tools there
const Tool *findTool(std::string_view id);  // nullptr if there is none
bool runsAs(const Tool &tool, std::wstring_view program);  // whether that is its app; a file name in lower case
const Tool *findProgram(std::wstring_view program);        // the first whose app that is, or nullptr
const char *ownDictation(const Tool &tool, bool inTerminal);  // the shortcut for it there, or nullptr
// Whose shortcut dictates in that tool's app, or nullptr. Tools that share a program have one between them: that of
// the first that can be dictated to in it.
const Tool *dictationOwner(const Tool &tool);
// What stands before the colon, if some tool has a link that begins so. Empty for any other link.
std::string linkScheme(std::string_view uri);
// A hook's message as the status rules are to see it: parsed, then translated by its tool.
std::optional<Event> readEvent(std::string_view datagram);

inline Json jsonNumber(std::string text) {
    Json json = jsonString(std::move(text));
    json.kind = Json::Kind::Number;
    return json;
}

}  // namespace tl
