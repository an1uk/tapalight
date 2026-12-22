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

// The exec form: no shell reads the path.
Json entry(const std::wstring &hookExe) {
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
};

}  // namespace tl::claude
