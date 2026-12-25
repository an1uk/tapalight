// Codex keeps a table in config.toml for each hook it has been asked about:
//
//     [hooks.state.'C:\Users\someone\.codex\hooks.json:session_start:0:0']
//     trusted_hash = "sha256:..."
//
// The key is the hooks file, the event in snake case, the number of the group in that event's list and the number
// of the hook in the group. `enabled = false` turns the hook off. Read from its source and seen in a real file on
// 2026-12-23. Only this form is read, which is the one Codex writes.
#include "tools/codex_trust.h"

#include <cwctype>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>

#include "core/text.h"

namespace tl::codex {

namespace {

std::string_view trimmed(std::string_view text) {
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) text.remove_prefix(1);
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t' || text.back() == '\r')) text.remove_suffix(1);
    return text;
}

// "SessionStart" as Codex names it in a key.
std::wstring snake(std::string_view event) {
    std::wstring name;
    for (const char c : event) {
        const bool capital = c >= 'A' && c <= 'Z';
        if (capital && !name.empty()) name += L'_';
        name += static_cast<wchar_t>(capital ? c - 'A' + 'a' : c);
    }
    return name;
}

// A path or a key as it is compared: Windows takes either slash and either case for the same file, and a longer form.
std::wstring spelt(std::wstring_view text) {
    std::wstring same;
    if (text.starts_with(L"\\\\?\\UNC\\")) {
        text.remove_prefix(8);
        same = L"\\\\";
    } else if (text.starts_with(L"\\\\?\\")) {
        text.remove_prefix(4);
    }
    for (const wchar_t c : text) same += c == L'/' ? L'\\' : static_cast<wchar_t>(std::towlower(c));
    return same;
}

// Takes `word` from the front of the line, and any spaces after it.
bool take(std::string_view &line, std::string_view word) {
    if (!line.starts_with(word)) return false;
    line = trimmed(line.substr(word.size()));
    return true;
}

// The key of a line that opens a table of hooks.state, or nothing for any other line.
std::optional<std::string> stateKey(std::string_view line) {
    if (!take(line, "[") || !take(line, "hooks") || !take(line, ".") || !take(line, "state") || !take(line, ".") ||
        line.empty())
        return std::nullopt;
    const char quote = line.front();
    if (quote != '\'' && quote != '"') return std::nullopt;
    std::string key;
    size_t at = 1;
    while (at < line.size() && line[at] != quote) {
        if (quote == '"' && line[at] == '\\') {
            // Only the two a path needs; a key written with any other is not one of ours.
            at++;
            if (at == line.size() || (line[at] != '\\' && line[at] != '"')) return std::nullopt;
            key += line[at];
            at++;
            continue;
        }
        key += line[at];
        at++;
    }
    if (at >= line.size()) return std::nullopt;
    line = trimmed(line.substr(at + 1));
    return take(line, "]") && (line.empty() || line.front() == '#') ? std::optional(key) : std::nullopt;
}

}  // namespace

bool trusts(std::string_view configToml, std::wstring_view hooksFile, std::span<const HookPlace> hooks) {
    if (hooks.empty()) return false;
    std::set<std::wstring> trusted;
    std::optional<std::string> key;  // of the table the lines are in, if it is one of hooks.state
    bool hash = false, off = false;
    const auto close = [&] {
        try {
            if (key && hash && !off) trusted.insert(spelt(wide(*key)));
        } catch (const std::invalid_argument &) {
            // Not UTF-8: no key of ours.
        }
        key.reset();
        hash = off = false;
    };
    while (!configToml.empty()) {
        const size_t end = configToml.find('\n');
        const std::string_view line = trimmed(configToml.substr(0, end));
        configToml.remove_prefix(end == std::string_view::npos ? configToml.size() : end + 1);
        if (line.starts_with("[")) {
            close();
            key = stateKey(line);
            continue;
        }
        const size_t equals = line.find('=');
        if (!key || equals == std::string_view::npos) continue;
        const std::string_view name = trimmed(line.substr(0, equals)), value = trimmed(line.substr(equals + 1));
        if (name == "trusted_hash")
            hash = value.size() > 2 && (value.front() == '"' || value.front() == '\'') && value[1] != value.front();
        else if (name == "enabled")
            off = value.starts_with("false");
    }
    close();
    const std::wstring file = spelt(hooksFile);
    for (const HookPlace &place : hooks)
        if (!trusted.contains(file + L":" + snake(place.event) + L":" + std::to_wstring(place.group) + L":" +
                              std::to_wstring(place.hook)))
            return false;
    return true;
}

}  // namespace tl::codex
