// Everything the app knows about Codex.
#include "tools/codex.h"

#include <algorithm>
#include <system_error>
#include <vector>

#include "core/files.h"
#include "core/text.h"
#include "tools/codex_path_chars.h"
#include "tools/codex_review.h"
#include "tools/codex_trust.h"
#include "tools/tool.h"

namespace tl::codex {

namespace {

constexpr std::string_view kEvents[] = {
    "SessionStart", "SessionEnd", "UserPromptSubmit", "PreToolUse", "PostToolUse", "PermissionRequest", "Stop",
    "SubagentStart", "SubagentStop", "Interrupt",
};

// Whether both shells read this character of an unquoted path as itself.
bool plain(wchar_t c) {
    if (std::wstring_view(L"_-.:\\/~").find(c) != std::wstring_view::npos) return true;
    const auto after = std::upper_bound(std::begin(kCodexPathChars), std::end(kCodexPathChars), c,
                                        [](wchar_t unit, const CodeRange &range) { return unit < range.first; });
    return after != std::begin(kCodexPathChars) && c <= std::prev(after)->last;
}

// Codex runs this through a shell, which may be PowerShell or the Command Prompt. A quoted path followed
// by an argument is a syntax error in PowerShell, so a path that needs quotes goes through cmd.
std::wstring commandLine(const std::wstring &exe) {
    if (!exe.empty() && std::all_of(exe.begin(), exe.end(), plain)) return exe + L" codex";
    if (exe.find_first_of(L"&<>()@^|%!$`\"") != std::wstring::npos)
        throw SettingsError("Codex cannot safely run a program from " + utf8(exe) +
                            ": the folder name has a character a shell would misread.");
    return L"cmd /d /c \"" + exe + L"\" codex";
}

// Codex gives these two no more than 3 seconds, and says so each time it is asked for more. They are also its newest:
// one from before 0.150 does not know them both, though it already asks its user to trust hooks.
constexpr std::string_view kNewest[] = {"SessionEnd", "Interrupt"};

bool newest(std::string_view event) { return std::ranges::find(kNewest, event) != std::end(kNewest); }

Json entry(const std::wstring &hookExe, std::string_view event) {
    const std::string line = utf8(commandLine(hookExe));
    Json hook;
    hook.kind = Json::Kind::Object;
    hook.members = {{"type", jsonString("command")},
                    {"command", jsonString(line)},
                    {"commandWindows", jsonString(line)},
                    {"timeout", jsonNumber(newest(event) ? "3" : "5")}};
    return hook;
}

// By Codex's own record of what its user has trusted, beside the hooks file.
bool accepted(const std::filesystem::path &file, const Tool &) {
    const std::string config = readFile(file.parent_path() / L"config.toml", true).value_or("");
    std::vector<HookPlace> places = ourHooks(file);
    // An old Codex never asks about these, so that its user could not end the wait.
    std::erase_if(places, [](const HookPlace &place) { return newest(place.event); });
    if (trusts(config, file.native(), places)) return true;
    // If CODEX_HOME is set, Codex names the file by where that folder really is.
    std::error_code error;
    const std::filesystem::path folder = std::filesystem::canonical(file.parent_path(), error);
    return !error && trusts(config, (folder / file.filename()).native(), places);
}

void translate(Event &e) {
    // Codex forks short-lived helper sessions, which say so only when they start.
    if (e.name == "SessionStart" && e.source == "fork") e.provisionalHelper = true;
    // It says nothing when a request is refused, nor when an approved command goes on in the background.
    if (e.name == "PermissionRequest") e.looseAsk = true;
    // A sub-agent speaks with the session of the chat it works for, whose own turn these do not begin or end.
    if (e.agent && e.name == "UserPromptSubmit") e.name = "SubagentStart";
    if (e.agent && e.name == "Interrupt") e.name = "SubagentStop";
}

bool reviewsItselfBeside(const std::filesystem::path &file) {
    return reviewsItself(readFile(file.parent_path() / L"config.toml", true).value_or(""));
}

constexpr std::wstring_view kPrograms[] = {L"chatgpt.exe", L"codex.exe"};

// As installed on 2026-12-22, when it named itself ChatGPT.
constexpr AiApp kApp{
    .name = L"Codex",
    .programs = kPrograms,
    .startId = L"OpenAI.Codex_2p2nqsd0c76g0!App",
    .dictation = "Ctrl+Shift+D",
    .listening = Listening::Tapped,
    .dictationNote = L"Do not give Codex's system-wide dictation the same key as another app's.",
    .newLink = "codex://threads/new",
    .sessionLink = "codex://threads/",
};

}  // namespace

extern const Tool tool{
    .hook = &hook,
    .name = L"Codex",
    .storageKey = "Codex",
    .variable = L"CODEX_HOME",
    .folder = L".codex",
    .file = L"hooks.json",
    .events = kEvents,
    .entry = entry,
    .translate = translate,
    .cannotReport = L"Failed",
    // The places are those Codex's own page on hooks names: https://learn.chatgpt.com/docs/hooks, 2026-12-24.
    .connectedNote = L"One step is left, in Codex. It runs Tapalight's hooks only once you have trusted them there, "
                     L"and tells Tapalight nothing until then.\r\n\r\n"
                     L"In the Codex app, select Review hooks where you type, or open Settings > Hooks. In a terminal, "
                     L"type /hooks in Codex. Trust the hooks that run tapalight-hook.exe, then start a new chat.\r\n\r\n"
                     L"The AI tools page says \"Waiting\" until that is done.",
    .shellCommand = true,
    .app = &kApp,
    .accepted = accepted,
    .acceptNote = L"In Codex: Settings > Hooks, or /hooks in a terminal",
    .acceptedNote = L"If Codex asks you to review these hooks again, trust the ones that run tapalight-hook.exe. It "
                    L"does not run them until then.",
    .reviewsItself = reviewsItselfBeside,
};

}  // namespace tl::codex
