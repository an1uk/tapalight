// The native side of the parity check: parity <inputs> <work> <output>. See run.ps1. Parity.cs is the
// same program over the C# code, line for line. It reaches no device, port, registry or real folder.
#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "app/connections.h"
#include "core/files.h"
#include "core/text.h"
#include "tools/tool.h"

namespace fs = std::filesystem;
using namespace tl;

namespace {

std::string out;
int problems = 0, crashes = 0;

void line(const std::string &text) { out += text + "\n"; }

std::string b64(std::string_view bytes) {
    constexpr char digits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string result = "b64:";
    for (size_t i = 0; i < bytes.size(); i += 3) {
        unsigned group = 0;
        const size_t count = std::min<size_t>(3, bytes.size() - i);
        for (size_t k = 0; k < 3; ++k) group = group << 8 | (k < count ? static_cast<unsigned char>(bytes[i + k]) : 0);
        for (size_t k = 0; k < 4; ++k) result += k <= count ? digits[group >> (18 - 6 * k) & 63] : '=';
    }
    return result;
}

std::string file64(const fs::path &file) {
    const auto bytes = readFile(file);
    return bytes ? b64(*bytes) : "-";
}

std::string read(const fs::path &file) {
    const auto bytes = readFile(file);
    if (!bytes) {
        std::fprintf(stderr, "missing input\n");
        std::exit(1);
    }
    return *bytes;
}

// The pieces between separators; empty ones are dropped, as Parity.cs drops them.
std::vector<std::string> split(std::string_view text, char separator) {
    std::vector<std::string> parts;
    for (size_t at = 0; at < text.size();) {
        const size_t end = std::min(text.find(separator, at), text.size());
        if (end > at) parts.emplace_back(text.substr(at, end - at));
        at = end + 1;
    }
    return parts;
}

template <class Action>
std::string attempt(Action action) {
    try {
        action();
        return "ok";
    } catch (const SettingsError &) {
        return "refused";
    } catch (const std::exception &e) {
        ++crashes;
        std::fprintf(stderr, "crash: %s\n", e.what());
        return "CRASH";
    }
}

const char *status(Status value) {
    constexpr const char *names[] = {"Idle", "Running", "Done", "Failed", "Attention"};
    return names[static_cast<int>(value)];
}

std::string unhex(const std::string &hex) {
    std::string bytes;
    if (hex == "-") return bytes;
    for (size_t i = 0; i + 1 < hex.size(); i += 2)
        bytes += static_cast<char>(std::stoi(hex.substr(i, 2), nullptr, 16));
    return bytes;
}

void events(const fs::path &inputs) {
    StatusBoard board;
    int number = 0;
    for (const std::string &text : split(read(inputs / L"events.txt"), '\n')) {
        ++number;
        const auto part = split(text, ' ');
        if (part[0] == "S") {
            board = StatusBoard();
            line("S");
            continue;
        }
        if (part[0] == "F") {
            board.forget(part[1]);
            continue;
        }
        const double now = std::stod(part[1]);
        std::string parsed = "-", own = "-";
        if (part[0] == "E") {
            const auto event = readEvent(unhex(part[2]));
            parsed = event ? "1" : "0";
            if (event) {
                board.handle(*event, now);
                own = status(board.sessionStatus(event->tool, event->session, now));
            }
        }
        line(std::to_string(number) + " " + parsed + " " + own + " " + status(board.display(now)));
    }
}

void paths(const fs::path &inputs) {
    int number = 0;
    for (const std::string &text : split(read(inputs / L"paths.txt"), '\n')) {
        for (const Tool *tool : allTools()) {
            const Env env = [&](const wchar_t *name) -> std::optional<std::wstring> {
                if (text == "unset" || std::wstring_view(name) != tool->variable) return std::nullopt;
                return wide(std::string_view(text).substr(1));
            };
            line("path " + std::to_string(number) + " " + std::string(tool->storageKey) + " " +
                 b64(utf8(settingsFile(*tool, env, L"H:\\home").native())));
        }
        ++number;
    }
}

fs::path folder, target;

void reset(const fs::path &source) {
    fs::remove_all(folder);
    fs::create_directories(folder);
    if (fs::exists(source)) fs::copy_file(source, target);
}

std::string files() {
    std::vector<std::string> others;
    for (const auto &entry : fs::directory_iterator(folder)) {
        if (entry.path().filename() == target.filename()) continue;
        const std::wstring name = entry.path().filename().native();
        const bool backup = name.starts_with(L"settings.json.tapalight-") && name.ends_with(L".bak");
        others.push_back((backup ? std::string("bak") : utf8(name)) + " " + file64(entry.path()));
    }
    std::sort(others.begin(), others.end());
    std::string result = file64(target);
    for (const std::string &other : others) result += " " + other;
    return result;
}

std::string state() {
    const Link link = linkState(target).first;
    if (link == Link::Problem) ++problems;
    return link == Link::Connected ? "yes" : "no";
}

void settings(const fs::path &inputs, const fs::path &work) {
    folder = work / L"s";
    target = folder / L"settings.json";
    for (const std::string &text : split(read(inputs / L"settings.txt"), '\n')) {
        const size_t tab = text.find('\t');
        const std::string name = text.substr(0, tab);
        const fs::path hook = wide(text.substr(tab + 1)), source = inputs / L"settings" / wide(name + ".json");

        reset(source);
        line(name + " original state " + state());
        const std::string removed = attempt([&] { disconnectHooks(target); });
        line(name + " original disconnect " + removed + " " + files());

        for (const Tool *tool : allTools()) {
            const std::string app(tool->storageKey);
            reset(source);
            const std::string connected = attempt([&] { tool->connect(target, *tool, hook); });
            line(name + " " + app + " connect " + connected + " " + files());
            line(name + " " + app + " state " + state());
            const std::string disconnected = attempt([&] { tool->disconnect(target); });
            line(name + " " + app + " disconnect " + disconnected + " " + files());
        }
    }
}

// The same scenarios as Parity.cs, in two ways: connected here from the start, and, saying nothing unless
// it goes differently, taken over from what 0.1.0 left behind.
void connections(const fs::path &inputs, const fs::path &work) {
    const fs::path hook = wide(read(inputs / L"hook.txt"));
    for (int scenario = 0; scenario < 8; ++scenario) {
        const Tool &tool = *findTool(scenario & 1 ? "codex" : "claude");
        const bool moved = scenario & 2, again = scenario & 4;
        const fs::path root = work / (L"c" + std::to_wstring(scenario));
        const fs::path first = root / L"first \u00e9 \u6f22 \U0001F600 & more", second = root / L"second",
                       data = root / L"data";
        const fs::path file = tool.file;
        const std::string number = "connections " + std::to_string(scenario) + " ";

        fs::path pointed = first;
        const Env env = [&](const wchar_t *) -> std::optional<std::wstring> { return pointed.native(); };
        Connections links(data, false, env, root / L"home", hook);
        const auto say = [&](const std::string &step, const std::string &result) {
            line(number + step + " " + result + " connected=" +
                 (links.linkState(tool).first == Link::Connected ? "True" : "False") + " " + file64(first / file) + " " +
                 file64(second / file));
        };
        const auto run = [&](bool takeOver) {
            fs::remove_all(root);
            fs::create_directories(first);
            fs::create_directories(second);
            fs::create_directories(data);
            pointed = first;
            if (takeOver) {
                const fs::path saved = inputs / L"upgrade" / std::to_wstring(scenario);
                fs::copy_file(saved / L"connections.json", data / L"connections.json");
                fs::copy_file(saved / L"connected.json", first / file);
            } else {
                writeFile(first / file, "{\n  \"model\": \"x\"\n}\n");
                say("connect", attempt([&] { links.connect(tool); }));
            }
        };

        run(false);
        if (moved) pointed = second;
        say("moved", "ok");
        if (again) {
            const std::string result = attempt([&] { links.connect(tool); });
            say("again", result);
        }
        std::string stored = number + "stored";
        std::string text = read(data / L"connections.json");
        auto parsed = parseJson(text);
        std::sort(parsed->members.begin(), parsed->members.end(),
                  [](const auto &a, const auto &b) { return a.first < b.first; });
        for (const auto &[key, value] : parsed->members) stored += " " + key + " " + b64(value.text);
        line(stored);
        const std::string result = attempt([&] { links.disconnect(tool); });
        say("disconnect", result);

        // Taken over: 0.1.0's list alone must lead to its file, even once the variable points elsewhere.
        run(true);
        pointed = second;
        const bool found = links.linkState(tool).first == Link::Connected;
        const std::string removed = attempt([&] { links.disconnect(tool); });
        const bool left = read(first / file).find("tapalight-hook") != std::string::npos;
        if (!found || removed != "ok" || left)
            line(number + "upgrade FAILED found=" + std::to_string(found) + " " + removed + " left=" + std::to_string(left));
        else
            std::printf("upgrade %d: 0.1.0's connection found and removed\n", scenario);
    }
}

}  // namespace

int wmain(int argc, wchar_t **argv) {
    if (argc != 4) return 2;
    const fs::path inputs = argv[1], work = argv[2], output = argv[3];
    events(inputs);
    paths(inputs);
    settings(inputs, work);
    connections(inputs, work);
    writeFile(output, out);
    std::printf("native: %d settings states reported as a problem (0.1.0 said not connected), %d crashes\n", problems,
                crashes);
    return crashes ? 1 : 0;
}
