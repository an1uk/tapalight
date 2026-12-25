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

// The tool the hook's argument names; Claude Code if it names none.
inline const HookTool &toolFor(std::wstring_view argument) {
    for (const HookTool &tool : kHookTools)
        if (std::ranges::equal(argument, tool.id)) return tool;
    return claude::hook;
}

// The message to send for this input, or "" if the input is not one JSON object or bears another program's mark.
inline std::string message(std::string_view input, const HookTool &tool) {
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

    // Every value passed safe(), so none needs escaping.
    std::string out = "{\"app\":\"";
    out.append(tool.id) += '"';
    for (const auto &[key, value] : fields)
        out.append(",\"").append(key).append("\":\"").append(value).append("\"");
    if (has_tasks) {
        out += ",\"background_tasks\":[";
        for (size_t k = 0; k < tasks.size(); ++k)
            out.append(k ? ",\"" : "\"").append(tasks[k]).append("\"");
        out += ']';
    }
    return out + '}';
}

}  // namespace tl::hook
