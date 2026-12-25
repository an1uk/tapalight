// What is asked of Codex's two readers of config.toml for every input: by the fuzz target on GitHub, and by the unit
// tests on Windows, of the real readers and of wrong ones. No part of the app. It reaches no Windows header: this is
// built on Linux too.
#pragma once
#include <algorithm>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "core/text.h"
#include "tools/codex_review.h"
#include "tools/codex_trust.h"

namespace tl::codex {

using TrustReader = bool (*)(std::string_view, std::wstring_view, std::span<const HookPlace>);
using ReviewReader = bool (*)(std::string_view);

// The rule that a reader breaks on this input, or nullptr. The input is a byte that says how many hooks are asked
// about (its two lowest bits) and whether their keys are written in double quotes (the next bit), a byte for each
// of three hooks (two bits each for the event, the group and the place in it), the path of the hooks file up to
// the first line end, and after that the text of a config.toml.
inline const char *brokenRule(std::string_view input, TrustReader trustReader = trusts,
                              ReviewReader reviewReader = reviewsItself) {
    static constexpr std::string_view kEvents[][2] = {{"SessionStart", "session_start"},
                                                      {"PreToolUse", "pre_tool_use"},
                                                      {"Stop", "stop"},
                                                      {"UserPromptSubmit", "user_prompt_submit"}};
    if (input.size() < 4) return nullptr;
    const bool doubled = (input[0] & 4) != 0;
    const size_t lineEnd = input.find('\n', 4);
    const std::string_view path = input.substr(4, lineEnd == input.npos ? input.npos : lineEnd - 4);
    // The end of the input as it is, not a copy of it: the fuzzer gives a block of exactly that size, so that a
    // reader which looks past the end of the text is caught.
    const std::string_view text = lineEnd == input.npos ? input.substr(input.size()) : input.substr(lineEnd + 1);
    const std::string copy(text);

    // What Codex would write on trusting each hook, and the same with each hook turned off.
    std::vector<HookPlace> hooks;
    std::string written, off;
    for (size_t i = 1; i <= static_cast<size_t>(input[0] & 3); i++) {
        const unsigned b = static_cast<unsigned char>(input[i]);
        const size_t group = (b >> 2) & 3, hook = (b >> 4) & 3;
        hooks.push_back({std::string(kEvents[b & 3][0]), group, hook});
        std::string key(path);
        key.append(":").append(kEvents[b & 3][1]);
        key += ":" + std::to_string(group) + ":" + std::to_string(hook);
        std::string table = doubled ? "[hooks.state.\"" : "[hooks.state.'";
        for (const char c : key) {
            if (doubled && (c == '\\' || c == '"')) table += '\\';
            table += c;
        }
        table += doubled ? "\"]\n" : "']\n";
        table += "trusted_hash = \"sha256:ab12\"\n";
        written += table;
        off += table + "enabled = false\n";
    }
    // Whether the path is one that could be written that way at all.
    bool writable = doubled || path.find('\'') == path.npos;
    std::wstring file;
    try {
        file = wide(path);
    } catch (const std::invalid_argument &) {
        writable = false;  // not UTF-8
    }

    if (trustReader(text, file, {})) return "trusts hooks when there are none";
    const bool trusted = trustReader(text, file, hooks);
    if (trusted && text.find("trusted_hash") == text.npos) return "trusts hooks where no trusted hash is written";
    if (!hooks.empty()) {
        const bool seen = trustReader(copy + "\n" + written, file, hooks);  // asked of a path that is not UTF-8 too
        if (writable && !seen) return "does not trust what Codex would write";
        const bool each = std::all_of(hooks.begin(), hooks.end(), [&](const HookPlace &one) {
            return trustReader(text, file, std::span<const HookPlace>(&one, 1));
        });
        if (each != trusted) return "trusts all the hooks but not each, or each but not all";
    }
    if (trustReader(copy + "\n", file, hooks) != trusted || trustReader(copy + "\n[x]\n", file, hooks) != trusted)
        return "trusts otherwise after a line end or another table at the end";
    if (trustReader(copy + "\n" + off, file, hooks) != trusted)
        return "trusts otherwise once the same hooks, turned off, are written after";

    // Also with the setting put first, so that what follows a plain yes is tried.
    const std::string first = "approvals_reviewer = \"auto_review\"\n" + copy;
    for (const std::string_view toml : {text, std::string_view(first)}) {
        const bool itself = reviewReader(toml);
        if (itself && (toml.find("approvals_reviewer") == toml.npos ||
                       (toml.find("auto_review") == toml.npos && toml.find("guardian_subagent") == toml.npos)))
            return "says Codex reviews its own requests where the settings do not";
        const std::string same(toml);
        if (reviewReader(same + "\n") != itself || reviewReader(same + "\n[x]\n") != itself)
            return "says otherwise who reviews after a line end or another table at the end";
    }
    return nullptr;
}

}  // namespace tl::codex
