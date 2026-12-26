// Everything the app knows about Claude Code.
#include "tools/claude_code.h"

#include "core/text.h"
#include "tools/tool.h"

namespace tl::claude {

namespace {

constexpr std::string_view kEvents[] = {
    "SessionStart", "SessionEnd", "UserPromptSubmit", "PreToolUse", "PostToolUse", "PostToolUseFailure",
    "PermissionRequest", "PermissionDenied", "Notification", "Elicitation", "ElicitationResult", "Stop",
    "StopFailure", "SubagentStart", "SubagentStop", "Interrupt",
};

// The exec form: no shell reads the path. It is also what lets a tool call go on when this program cannot be run:
// where Git Bash is missing, Claude Code from 2.1.299 may stop the call if a hook that goes through a shell fails
// (its page on hooks and its changelog, read on 2026-12-24). So no "onFailure" is written, which older versions do
// not know.
Json entry(const std::wstring &hookExe, std::string_view) {
    Json args;
    args.kind = Json::Kind::Array;
    args.items.push_back(jsonString("claude"));
    Json hook;
    hook.kind = Json::Kind::Object;
    hook.members = {{"type", jsonString("command")},
                    {"command", jsonString(utf8(hookExe))},
                    {"args", std::move(args)},
                    {"timeout", jsonNumber("5")}};
    return hook;
}

void translate(Event &) {}

constexpr std::wstring_view kPrograms[] = {L"claude.exe"};

// As installed on 2026-12-22. hostLink is in no documentation; on 2026-12-25 it went to the chat it names, from another
// chat and with the app minimised.
constexpr AiApp kApp{
    .name = L"Claude",
    .programs = kPrograms,
    .startId = L"AnthropicPBC.Claude_fnn82j28hfe8t!Claude",
    .dictation = "RightCtrl",
    .listening = Listening::Held,
    .realKeyOnly = true,  // seen on 2026-12-23
    .dictationNote = L"In Claude, open Settings, Desktop app, Quick write and turn on \"Dictate anywhere\". Hold the "
                     L"key while you speak.",
    .waitingLink = "claude://code/needs-input",
    .newLink = "claude://code/new",
    .hostLink = "claude://code/continue?session=",
};

}  // namespace

extern const Tool tool{
    .hook = &hook,
    .name = L"Claude Code",
    .storageKey = "Claude",
    .variable = L"CLAUDE_CONFIG_DIR",
    .folder = L".claude",
    .file = L"settings.json",
    .events = kEvents,
    .entry = entry,
    .translate = translate,
    .cannotReport = L"",
    .connectedNote = L"Restart any Claude sessions that are already open.",
    .app = &kApp,
    .terminalDictation = "Space",
    .terminalNote = L"In a terminal, turn on /voice in Claude Code.",
    .modeKey = "Shift+Tab",  // from its documentation, read on 2026-12-23
};

}  // namespace tl::claude
