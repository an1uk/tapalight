// What the hook program says about one event: the allow-listed fields of its input, and nothing else.
// Apart from hook.cpp so that the tests can give it a tool of their own, and so that the shared fuzz target
// (fuzz/fuzz_parsers.cpp), which is built on Linux, can include it: nothing of Windows may go in here.
#pragma once
#include <algorithm>
#include <cctype>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "tools/list.h"

namespace tl::hook {

// A small strict JSON reader that keeps only what is asked for and skips the rest.
struct Reader {
    std::string_view s;
    size_t i = 0;
    bool ok = true;

    bool fail() { ok = false; return false; }
    void space() { while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r' || s[i] == '\n')) ++i; }
    bool eat(char c) { space(); if (i < s.size() && s[i] == c) { ++i; return true; } return false; }
    char peek() { space(); return i < s.size() ? s[i] : '\0'; }

    // The raw text between the quotes; escapes are left as they are.
    bool string(std::string_view &out) {
        if (!eat('"')) return fail();
        const size_t start = i;
        while (i < s.size() && s[i] != '"') i += s[i] == '\\' ? 2 : 1;
        if (i >= s.size()) return fail();
        out = s.substr(start, i++ - start);
        return true;
    }

    bool skip(int depth = 0) {
        if (depth > 500) return fail();
        const char c = peek();
        std::string_view text;
        if (c == '"') return string(text);
        if (c == '{' || c == '[') {
            const char close = c == '{' ? '}' : ']';
            ++i;
            if (eat(close)) return true;
            do {
                if (close == '}' && (!string(text) || !eat(':'))) return fail();
                if (!skip(depth + 1)) return false;
            } while (eat(','));
            return eat(close) || fail();
        }
        const size_t start = i;
        while (i < s.size() && (isalnum(static_cast<unsigned char>(s[i])) || s[i] == '-' || s[i] == '+' || s[i] == '.')) ++i;
        return i > start || fail();
    }

    // Calls value(key) for each member; value must consume it.
    template <class F> bool object(F value) {
        if (!eat('{')) return fail();
        if (eat('}')) return true;
        do {
            std::string_view key;
            if (!string(key) || !eat(':')) return fail();
            value(key);
            if (!ok) return false;
        } while (eat(','));
        return eat('}') || fail();
    }
};

inline bool safe(std::string_view v) {
    if (v.empty() || v.size() > 80) return false;
    for (const char c : v)
        if (!(isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '.' || c == ':' || c == '-')) return false;
    return true;
}

inline bool listed(std::span<const std::string_view> names, std::string_view name) {
    return std::ranges::find(names, name) != names.end();
}

// Whether the app can read it: a message with one bad byte in it is dropped whole.
inline bool validUtf8(std::string_view text) {
    for (size_t i = 0; i < text.size();) {
        const auto at = [&](size_t k) { return static_cast<unsigned char>(text[k]); };
        const unsigned char first = at(i++);
        if (first < 0x80) continue;
        if (first < 0xC2 || first > 0xF4) return false;
        const size_t more = first < 0xE0 ? 1 : first < 0xF0 ? 2 : 3;
        if (text.size() - i < more) return false;
        // Too long a form, half of a surrogate pair, or beyond the last character.
        if ((first == 0xE0 && at(i) < 0xA0) || (first == 0xED && at(i) > 0x9F) || (first == 0xF0 && at(i) < 0x90) ||
            (first == 0xF4 && at(i) > 0x8F))
            return false;
        for (size_t k = 0; k < more; ++k)
            if ((at(i++) & 0xC0) != 0x80) return false;
    }
    return true;
}

// The last part of a path, which is given as it stands in the JSON. Nothing for a drive alone, nor for a name that
// cannot be passed on as it is: with an escape or a control character in it, not UTF-8, or too long for a folder's.
inline std::string_view folderOf(std::string_view raw) {
    std::string_view last;
    bool odd = false, lastOdd = false;
    size_t start = 0;
    const auto endAt = [&](size_t end) {
        if (end > start) {
            last = raw.substr(start, end - start);
            lastOdd = odd;
        }
        odd = false;
    };
    for (size_t i = 0; i < raw.size();) {
        const auto c = static_cast<unsigned char>(raw[i]);
        const size_t length = c == '\\' ? 2 : 1;
        const char meant = c != '\\' ? raw[i] : i + 1 < raw.size() ? raw[i + 1] : '\0';
        if (meant == '/' || (c == '\\' && meant == '\\')) {
            endAt(i);
            start = i + length;
        } else if (c == '\\' || c < 0x20 || c == 0x7F) {
            odd = true;
        }
        i += length;
    }
    endAt(raw.size());
    if (lastOdd || last.size() > 255 || last.ends_with(':') || !validUtf8(last)) return {};
    return last;
}

// Whether that is an id of the kind the tool's app gives its chats.
inline bool isHost(std::string_view id, const HookTool &tool) {
    if (tool.hostPrefix.empty() || !id.starts_with(tool.hostPrefix)) return false;
    id.remove_prefix(tool.hostPrefix.size());
    return !id.empty() && id.size() <= 64 && std::ranges::all_of(id, [](char c) {
        return isalnum(static_cast<unsigned char>(c)) || c == '-';
    });
}

// The tool the hook's argument names; Claude Code if it names none.
inline const HookTool &toolFor(std::wstring_view argument) {
    for (const HookTool &tool : kHookTools)
        if (std::ranges::equal(argument, tool.id)) return tool;
    return claude::hook;
}

// The message to send for this input, or "" if the input is not one JSON object or bears another program's mark.
// host is what the tool's hostVariable holds.
inline std::string message(std::string_view input, const HookTool &tool, std::string_view host = {}) {
    Reader r{input};
    if (input.substr(0, 3) == "\xEF\xBB\xBF") r.i = 3;
    std::map<std::string_view, std::string_view> fields;
    std::vector<std::string_view> tasks;
    bool has_tasks = false, foreign = false;

    r.object([&](std::string_view key) {
        if (listed(tool.foreignFields, key)) foreign = true;
        const bool name = key == "hook_event_name" || key == "tool_name" || key == "notification_type" ||
                          key == "source" || key == "reason" || listed(tool.extraNames, key);
        const bool id = key == "session_id" || key == "turn_id" || key == "prompt_id" || key == "tool_use_id" ||
                        key == "agent_id" || listed(tool.extraIds, key);
        std::string_view value;
        if ((name || id) && r.peek() == '"') {
            if (r.string(value) && safe(value))
                fields[key] = id && value.size() > 8 && !(tool.wholeSession && key == "session_id")
                                  ? value.substr(value.size() - 8)
                                  : value;
        } else if (key == "cwd" && r.peek() == '"') {
            if (r.string(value)) fields["folder"] = folderOf(value);
        } else if (key == "background_tasks" && r.peek() == '[') {
            has_tasks = true;
            r.eat('[');
            if (r.eat(']')) return;
            do {
                if (r.peek() != '{') { r.skip(); continue; }
                std::string_view type = "unknown";
                r.object([&](std::string_view field) {
                    std::string_view t;
                    if (field == "type" && r.peek() == '"') { if (r.string(t) && safe(t)) type = t; }
                    else r.skip();
                });
                tasks.push_back(type);
            } while (r.ok && r.eat(','));
            if (!r.eat(']')) r.fail();
        } else {
            r.skip();
        }
    });
    r.space();
    if (!r.ok || r.i != input.size() || foreign) return {};

    if (isHost(host, tool)) fields["host"] = host;

    // Every value passed safe(), folderOf() or isHost(), so none needs escaping.
    std::string out = "{\"app\":\"";
    out.append(tool.id) += '"';
    for (const auto &[key, value] : fields)
        if (!value.empty()) out.append(",\"").append(key).append("\":\"").append(value).append("\"");
    if (has_tasks) {
        out += ",\"background_tasks\":[";
        for (size_t k = 0; k < tasks.size(); ++k)
            out.append(k ? ",\"" : "\"").append(tasks[k]).append("\"");
        out += ']';
    }
    return out + '}';
}

}  // namespace tl::hook
