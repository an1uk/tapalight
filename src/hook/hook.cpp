// Claude Code and Codex run this for each hook event. It forwards a few allow-listed fields to
// Tapalight over loopback. It prints nothing and always exits 0, so it can never block a task.
// C++ because it runs on every tool call: it starts several times faster than a .NET program.
#include <winsock2.h>
#include <windows.h>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace {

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

bool safe(std::string_view v) {
    if (v.empty() || v.size() > 80) return false;
    for (const char c : v)
        if (!(isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '.' || c == ':' || c == '-')) return false;
    return true;
}

std::string read_all() {
    std::string data;
    const HANDLE in = GetStdHandle(STD_INPUT_HANDLE);
    char buffer[65536];
    DWORD n = 0;
    while (ReadFile(in, buffer, sizeof buffer, &n, nullptr) && n > 0) data.append(buffer, n);
    return data;
}

std::string message(std::string_view input, const char *app) {
    Reader r{input};
    if (input.substr(0, 3) == "\xEF\xBB\xBF") r.i = 3;
    std::map<std::string_view, std::string_view> fields;
    std::vector<std::string_view> tasks;
    bool has_tasks = false;

    r.object([&](std::string_view key) {
        const bool name = key == "hook_event_name" || key == "tool_name" || key == "notification_type" ||
                          key == "source" || key == "reason";
        const bool id = key == "session_id" || key == "turn_id" || key == "prompt_id" || key == "tool_use_id" ||
                        key == "agent_id";
        std::string_view value;
        if ((name || id) && r.peek() == '"') {
            if (r.string(value) && safe(value))
                fields[key] = id && value.size() > 8 ? value.substr(value.size() - 8) : value;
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
    if (!r.ok || r.i != input.size()) return {};

    // Every value passed safe(), so none needs escaping.
    std::string out = std::string("{\"app\":\"") + app + '"';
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

void send(const std::string &text) {
    int port = 47652;
    wchar_t env[8];
    if (GetEnvironmentVariableW(L"TAPALIGHT_PORT", env, 8) > 0) port = _wtoi(env);
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return;
    const SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s != INVALID_SOCKET) {
        sockaddr_in to{};
        to.sin_family = AF_INET;
        to.sin_port = htons(static_cast<u_short>(port));
        to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        sendto(s, text.data(), static_cast<int>(text.size()), 0, reinterpret_cast<sockaddr *>(&to), sizeof to);
        closesocket(s);
    }
    WSACleanup();
}

}  // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR arguments, int) {
    try {
        const char *app = std::wstring_view(arguments) == L"codex" ? "codex" : "claude";
        const std::string out = message(read_all(), app);
        if (!out.empty()) send(out);
    } catch (...) {
        // Reporting a status must never affect the task being watched.
    }
    return 0;
}
