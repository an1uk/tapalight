#include "core/config_0_3.h"

namespace tl {

void renameOldAction(Binding &binding) {
    constexpr struct {
        const char *old, *action, *tool;
    } kActions[] = {{"ai-claude", "ai-open", "claude"},
                    {"ai-codex", "ai-open", "codex"},
                    {"ai-new-claude", "ai-new", "claude"},
                    {"ai-new-codex", "ai-new", "codex"}};
    for (const auto &[old, action, tool] : kActions)
        if (binding.action == old) {
            binding = {action, tool, ""};
            return;
        }
}

void readOldDictation(Json &value, Dictation &dictation) {
    constexpr struct {
        const char *name, *tool;
        bool inTerminal;
    } kShortcuts[] = {{"Claude", "claude", false}, {"Codex", "codex", false}, {"Terminal", "claude", true}};
    for (const auto &[name, tool, inTerminal] : kShortcuts)
        if (const Json *shortcut = value.find(name);
            shortcut && shortcut->kind == Json::Kind::String && shortcut->text.size() <= kLongestText)
            setShortcut(dictation, tool, inTerminal, shortcut->text);
}

}  // namespace tl
