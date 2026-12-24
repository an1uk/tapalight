#include "tools/codex_review.h"

#include <algorithm>
#include <optional>

namespace tl::codex {
namespace {

std::string_view trimmed(std::string_view text) {
    const size_t first = text.find_first_not_of(" \t\r");
    return first == text.npos ? "" : text.substr(first, text.find_last_not_of(" \t\r") - first + 1);
}

// Where the string that begins at this quote ends, or nothing if it does not.
std::optional<size_t> stringEnd(std::string_view text, size_t from) {
    const char quote = text[from];
    const bool lines = text.substr(from, 3) == std::string_view(quote == '"' ? "\"\"\"" : "'''");
    for (size_t i = from + (lines ? 3 : 1); i < text.size(); i++) {
        if (text[i] == '\\' && quote == '"') i++;
        else if (text[i] == '\n' && !lines) return std::nullopt;
        else if (text[i] == quote && !lines) return i + 1;
        else if (text[i] == quote && text.substr(i, 3) == text.substr(from, 3)) {
            i += 3;
            while (i < text.size() && text[i] == quote) i++;  // it may end in quotes of its own
            return i;
        }
    }
    return std::nullopt;
}

// Where the line on which this value ends does, past all its strings, lists and comments; nothing if it never ends.
std::optional<size_t> valueEnd(std::string_view text, size_t from) {
    int open = 0;
    for (size_t i = from; i < text.size();) {
        const char c = text[i];
        if (c == '"' || c == '\'') {
            const auto end = stringEnd(text, i);
            if (!end) return std::nullopt;
            i = *end;
            continue;
        }
        if (c == '#') {
            i = text.find('\n', i);
            if (i == text.npos) break;
            continue;
        }
        if (c == '[' || c == '{') open++;
        if (c == ']' || c == '}') open--;
        if (c == '\n' && open <= 0) return i;
        i++;
    }
    return open > 0 ? std::nullopt : std::optional(text.size());
}

// The text of a value that is one plain string with nothing but a comment after it.
std::optional<std::string_view> plainString(std::string_view value) {
    if (value.empty() || (value[0] != '"' && value[0] != '\'')) return std::nullopt;
    const size_t end = value.find(value[0], 1);
    if (end == value.npos) return std::nullopt;
    const std::string_view after = trimmed(value.substr(end + 1));
    if (!after.empty() && after[0] != '#') return std::nullopt;
    return value.substr(1, end - 1);
}

// The first name of a key, which may be quoted and may have others after it: a of a.b and of "a".b.
std::string_view firstName(std::string_view key) {
    if (!key.empty() && (key[0] == '"' || key[0] == '\'')) return key.substr(1, key.find(key[0], 1) - 1);
    return key.substr(0, key.find_first_of(". \t]"));
}

// A name written with \u and the like could be any.
bool mayBe(std::string_view name, std::string_view wanted) { return name == wanted || name.find('\\') != name.npos; }

}  // namespace

bool reviewsItself(std::string_view text) {
    if (text.starts_with("\xEF\xBB\xBF")) text.remove_prefix(3);
    bool reviewer = false, inTables = false;
    for (size_t at = 0; at < text.size();) {
        const size_t end = std::min(text.find('\n', at), text.size());
        std::string_view line = trimmed(text.substr(at, end - at));
        if (line.starts_with('[')) {
            inTables = true;
            line.remove_prefix(line.starts_with("[[") ? 2 : 1);
            const std::string_view name = firstName(trimmed(line));
            if (mayBe(name, "approval_policy") || name == "profile") return false;
        }
        const size_t equals = text.find('=', at);
        if (inTables || line.empty() || line.starts_with('#') || equals >= end) {
            at = end + 1;
            continue;
        }
        const auto valueStops = valueEnd(text, equals + 1);
        if (!valueStops) return false;
        const std::string_view key = trimmed(text.substr(at, equals - at)), name = firstName(key);
        const auto value = plainString(trimmed(text.substr(equals + 1, *valueStops - equals - 1)));
        if (mayBe(name, "profile")) return false;  // which may say otherwise
        // Under any other policy it is not known who is asked. on-failure is an older name of the same.
        if (name == "approval_policy" && (key != name || (value != "on-request" && value != "on-failure"))) return false;
        if (name == "approvals_reviewer")
            reviewer = key == name && (value == "auto_review" || value == "guardian_subagent");
        at = *valueStops + 1;
    }
    return reviewer;
}

}  // namespace tl::codex
