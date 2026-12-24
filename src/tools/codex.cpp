// Everything the app knows about Codex.
#include "tools/codex.h"

#include <algorithm>

#include "core/files.h"
#include "core/text.h"
#include "tools/codex_path_chars.h"
#include "tools/codex_review.h"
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

Json entry(const std::wstring &hookExe) {
    const std::string line = utf8(commandLine(hookExe));
    Json hook;
    hook.kind = Json::Kind::Object;
    hook.members = {{"type", jsonString("command")},
                    {"command", jsonString(line)},
                    {"commandWindows", jsonString(line)},
                    {"timeout", jsonNumber("5")}};
    return hook;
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
    .connectedNote = L"Codex will ask you to review and trust the new hooks. Until you do, it reports nothing.",
    .shellCommand = true,
    .app = &kApp,
    .reviewsItself = reviewsItselfBeside,
};

}  // namespace tl::codex
