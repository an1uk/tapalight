// A tool that runs our hooks only once its user has accepted them. Every file here is in a temporary folder.
#include <algorithm>
#include <string>
#include <vector>

#include "app/connections.h"
#include "app/labels.h"
#include "check.h"
#include "core/settings.h"
#include "core/text.h"
#include "temp.h"
#include "tools/codex_trust.h"
#include "tools/tool.h"

using namespace tl;

namespace {

const Tool &codexTool() { return *findTool("codex"); }

const wchar_t *kFile = L"C:\\Users\\someone\\.codex\\hooks.json";

// A table as Codex writes it, the key between those quotes.
std::string table(const std::string &key, char quote = '\'', const std::string &body = "trusted_hash = \"sha256:ab12\"\n") {
    return std::string("[hooks.state.") + quote + key + quote + "]\n" + body + "\n";
}

std::string keyOf(const std::string &path, const std::string &event, size_t group = 0, size_t hook = 0) {
    return path + ":" + event + ":" + std::to_string(group) + ":" + std::to_string(hook);
}

const std::vector<HookPlace> kTwo{{"SessionStart", 0, 0}, {"PreToolUse", 2, 1}};
const std::string kPath = "C:\\Users\\someone\\.codex\\hooks.json";

std::string both() { return table(keyOf(kPath, "session_start")) + table(keyOf(kPath, "pre_tool_use", 2, 1)); }

// A profile of its own, with the hook program as a file only.
struct Profile {
    TempDir dir;
    fs::path data = dir.path / L"data", home = dir.path / L"home", hook = dir.path / L"tapalight-hook.exe";
    std::optional<std::wstring> codexHome;
    Connections connections{data, false, [this](const wchar_t *name) {
                                return std::wstring_view(name) == L"CODEX_HOME" ? codexHome : std::nullopt;
                            }, home, hook};
    fs::path hooks = home / L".codex" / L"hooks.json", config = home / L".codex" / L"config.toml";
    Profile() { put(hook, ""); }
    // Whether Codex's user is known to have it still to do.
    bool waits() const { return connections.accepted(codexTool()) == false; }
    // What Codex would write on trusting every hook of ours in that file, but for those events.
    std::string trustAll(const std::vector<std::string> &but = {}) const {
        std::string toml = "model = \"some\"\n\n";
        for (const HookPlace &place : ourHooks(hooks)) {
            if (std::ranges::find(but, place.event) != but.end()) continue;
            std::string event;
            for (const char c : place.event) {
                if (c >= 'A' && c <= 'Z' && !event.empty()) event += '_';
                event += static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
            }
            toml += table(keyOf(utf8(hooks.native()), event, place.group, place.hook));
        }
        return toml;
    }
};

}  // namespace

TEST(our_hooks_are_found_where_they_stand) {
    TempDir dir;
    const fs::path file = dir.path / L"hooks.json";
    put(file, R"({"hooks":{"SessionStart":[{"hooks":[{"type":"command","command":"other.exe"}]}]}})");
    CHECK(ourHooks(file).empty());
    connectHooks(file, codexTool(), dir.path / L"tapalight-hook.exe");
    const auto places = ourHooks(file);
    REQUIRE(places.size() == codexTool().events.size());
    for (const HookPlace &place : places) {
        CHECK(place.group == (place.event == "SessionStart" ? 1u : 0u));
        CHECK(place.hook == 0);
    }
    CHECK(ourHooks(dir.path / L"none.json").empty());
}

TEST(our_hook_is_counted_among_the_others_of_its_group) {
    TempDir dir;
    const fs::path file = dir.path / L"hooks.json";
    put(file, R"({"hooks":{"Stop":[{"hooks":[{"type":"command","command":"other.exe"},)"
              R"({"type":"command","command":"C:\\p\\tapalight-hook.exe codex"}]}]}})");
    const auto places = ourHooks(file);
    REQUIRE(places.size() == 1);
    CHECK(places[0].event == "Stop");
    CHECK(places[0].group == 0);
    CHECK(places[0].hook == 1);
}

TEST(codex_trusts_what_has_a_hash_for_every_hook) {
    CHECK(codex::trusts(both(), kFile, kTwo));
    CHECK(codex::trusts("model = \"x\"\r\n[other]\r\na = 1\r\n" + both() + "[more]\nb = 2\n", kFile, kTwo));
    CHECK(!codex::trusts("", kFile, kTwo));
    CHECK(!codex::trusts(table(keyOf(kPath, "session_start")), kFile, kTwo));  // one of the two
    CHECK(!codex::trusts(table(keyOf(kPath, "session_start")) + table(keyOf(kPath, "pre_tool_use")), kFile, kTwo));
    CHECK(!codex::trusts(both(), kFile, {}));  // nothing of ours is there to be trusted
}

TEST(codex_trusts_nothing_of_another_file) {
    const std::string other = "C:\\Users\\someone\\project\\.codex\\hooks.json";
    CHECK(!codex::trusts(table(keyOf(other, "session_start")) + table(keyOf(other, "pre_tool_use", 2, 1)), kFile, kTwo));
}

TEST(codex_reads_a_key_however_it_is_quoted_or_spelt) {
    const std::string doubled = "C:\\\\Users\\\\someone\\\\.codex\\\\hooks.json";
    CHECK(codex::trusts(table(keyOf(doubled, "session_start"), '"') + table(keyOf(doubled, "pre_tool_use", 2, 1), '"'),
                        kFile, kTwo));
    const std::string spelt = "c:/users/SOMEONE/.codex/hooks.json";
    CHECK(codex::trusts(table(keyOf(spelt, "session_start")) + table(keyOf(spelt, "pre_tool_use", 2, 1)), kFile, kTwo));
    CHECK(codex::trusts(both(), L"\\\\?\\C:\\Users\\someone\\.codex\\hooks.json", kTwo));
    CHECK(codex::trusts("  [ hooks.state.'" + keyOf(kPath, "session_start") + "' ]  # trusted\n" +
                            "  trusted_hash   =   'sha256:ab12'\n" + table(keyOf(kPath, "pre_tool_use", 2, 1)),
                        kFile, kTwo));
}

TEST(codex_does_not_trust_a_hook_that_is_off_or_has_no_hash) {
    const std::string second = table(keyOf(kPath, "pre_tool_use", 2, 1));
    const auto first = [](const std::string &body) { return table(keyOf(kPath, "session_start"), '\'', body); };
    CHECK(!codex::trusts(first("trusted_hash = \"sha256:ab12\"\nenabled = false\n") + second, kFile, kTwo));
    CHECK(codex::trusts(first("enabled = true\ntrusted_hash = \"sha256:ab12\"\n") + second, kFile, kTwo));
    CHECK(!codex::trusts(first("trusted_hash = \"\"\n") + second, kFile, kTwo));
    CHECK(!codex::trusts(first("trusted_content_hash = \"sha256:ab12\"\n") + second, kFile, kTwo));
    CHECK(!codex::trusts(first("") + second, kFile, kTwo));
    // What follows the next table is not this one's.
    CHECK(!codex::trusts(first("") + "[other]\ntrusted_hash = \"sha256:ab12\"\n" + second, kFile, kTwo));
}

TEST(only_a_tool_that_asks_its_user_can_be_waited_for) {
    CHECK(findTool("claude")->accepted == nullptr);
    REQUIRE(codexTool().accepted != nullptr);
    CHECK(std::wstring_view(codexTool().acceptNote) == L"In Codex: Settings > Hooks, or /hooks in a terminal");
}

TEST(codex_accepts_once_its_settings_say_so) {
    Profile w;
    CHECK(w.connections.accepted(codexTool()) == std::nullopt);  // not connected
    w.connections.connect(codexTool());
    CHECK(!codexTool().accepted(w.hooks, codexTool()));  // no config.toml at all
    CHECK(w.waits());
    put(w.config, "model = \"some\"\n");
    CHECK(w.waits());
    put(w.config, w.trustAll());
    CHECK(codexTool().accepted(w.hooks, codexTool()));
    CHECK(w.connections.accepted(codexTool()) == true);
    // Connected again, the hooks stand where they stood, so what was trusted still is.
    w.connections.connect(codexTool());
    CHECK(!w.waits());
    w.connections.disconnect(codexTool());
    CHECK(!w.waits());
}

// A Codex that is too old to know an event never asks about it, so its user could not end the wait.
TEST(codex_is_not_waited_for_over_the_two_events_that_older_ones_do_not_know) {
    Profile w;
    w.connections.connect(codexTool());
    put(w.config, w.trustAll({"SessionEnd", "Interrupt"}));
    CHECK(!w.waits());
    for (const std::string_view event : codexTool().events) {
        if (event == "SessionEnd" || event == "Interrupt") continue;
        put(w.config, w.trustAll({std::string(event)}));
        CHECK(w.waits());
    }
}

// Codex names the hooks file by where its folder really is if CODEX_HOME is set.
TEST(codex_may_name_its_folder_otherwise_than_codex_home_does) {
    Profile w;
    fs::create_directories(w.home / L".codex");
    w.codexHome = (w.home / L"elsewhere" / L".." / L".codex").native();
    w.connections.connect(codexTool());
    REQUIRE(fs::exists(w.hooks));
    CHECK(w.waits());
    w.hooks = fs::canonical(w.home / L".codex") / L"hooks.json";  // the folder for temporary files may have a short name
    put(w.config, w.trustAll());
    CHECK(!w.waits());
}

TEST(a_folder_on_the_network_is_the_same_in_its_long_form) {
    const std::vector<HookPlace> one{{"Stop", 0, 0}};
    const std::string shared = "\\\\server\\share\\hooks.json", longer = "\\\\?\\UNC\\server\\share\\hooks.json";
    CHECK(codex::trusts(table(keyOf(longer, "stop")), L"\\\\server\\share\\hooks.json", one));
    CHECK(codex::trusts(table(keyOf(shared, "stop")), L"\\\\?\\UNC\\server\\share\\hooks.json", one));
}

TEST(a_tool_that_asks_nobody_is_never_waited_for) {
    Profile w;
    const Tool &claude = *findTool("claude");
    w.connections.connect(claude);
    CHECK(w.connections.linkState(claude).first == Link::Connected);
    CHECK(w.connections.accepted(claude) == std::nullopt);
}

TEST(a_settings_file_that_cannot_be_read_says_neither) {
    Profile w;
    w.connections.connect(codexTool());
    fs::create_directories(w.config);  // a folder where the file should be
    CHECK(w.connections.accepted(codexTool()) == std::nullopt);
}

TEST(the_row_says_who_is_waited_for_until_it_is_heard_from) {
    CHECK(tool_row_text(Link::Connected, "", std::nullopt, L"Codex") == L"Waiting for you to trust it in Codex");
    CHECK(tool_row_text(Link::Connected, "", 2.0, L"Codex") == L"Connected, last event 2 s ago");
    CHECK(tool_row_text(Link::Connected, "", std::nullopt, nullptr) == L"Connected, nothing heard yet");
    CHECK(tool_row_text(Link::NotConnected, "", std::nullopt, L"Codex") == L"Not connected");
    CHECK(tool_row_text(Link::Problem, "x", std::nullopt, L"Codex") == L"Problem: x");
}

TEST(codex_is_given_no_more_time_than_it_allows) {
    const auto timeout = [](std::string_view event) {
        Json entry = codexTool().entry(L"C:\\p\\tapalight-hook.exe", event);
        const Json *value = entry.find("timeout");
        return value ? value->text : std::string();
    };
    CHECK(timeout("SessionEnd") == "3");
    CHECK(timeout("Interrupt") == "3");
    CHECK(timeout("Stop") == "5");
    CHECK(timeout("SessionStart") == "5");
}
