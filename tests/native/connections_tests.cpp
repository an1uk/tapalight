// Every file these reach is in a temporary folder: the environment and the profile are pretended.
#include <string>

#include "app/connections.h"
#include "check.h"
#include "temp.h"

using namespace tl;

namespace {

// A profile with no tool folders, a data folder, and a hook program that is only a file.
struct World {
    TempDir dir;
    fs::path data = dir.path / L"data", home = dir.path / L"home", hook = dir.path / L"tapalight-hook.exe";
    std::optional<std::wstring> claudeFolder;
    Connections connections{data, false,
                            [this](const wchar_t *name) {
                                return std::wstring_view(name) == L"CLAUDE_CONFIG_DIR" ? claudeFolder : std::nullopt;
                            },
                            home, hook};
    const Tool &claude = *findTool("claude");
    World() { put(hook, ""); }
};

}  // namespace

TEST(connect_edits_the_default_file_and_remembers_it) {
    World w;
    CHECK(w.connections.linkState(w.claude).first == Link::NotConnected);
    w.connections.connect(w.claude);
    CHECK(get(w.home / L".claude" / L"settings.json").find("tapalight-hook") != std::string::npos);
    CHECK(get(w.data / L"connections.json").find("\"Claude\"") != std::string::npos);
    CHECK(w.connections.linkState(w.claude).first == Link::Connected);

    // The variable points elsewhere now: the file connected earlier still counts, and is disconnected.
    w.claudeFolder = (w.dir.path / L"elsewhere").native();
    CHECK(w.connections.linkState(w.claude).first == Link::Connected);
    w.connections.disconnect(w.claude);
    CHECK(get(w.home / L".claude" / L"settings.json").find("tapalight-hook") == std::string::npos);
    CHECK(w.connections.linkState(w.claude).first == Link::NotConnected);
    CHECK(!fs::exists(w.dir.path / L"elsewhere"));
}

TEST(a_second_tool_keeps_the_first_one_remembered) {
    World w;
    w.connections.connect(w.claude);
    w.connections.connect(*findTool("codex"));
    const std::string text = get(w.data / L"connections.json");
    CHECK(text.find("\"Claude\"") != std::string::npos);
    CHECK(text.find("\"Codex\"") != std::string::npos);
}

TEST(a_settings_file_that_cannot_be_understood_is_a_problem) {
    World w;
    fs::create_directories(w.home / L".claude");
    put(w.home / L".claude" / L"settings.json", "not json");
    const auto [link, message] = w.connections.linkState(w.claude);
    CHECK(link == Link::Problem);
    CHECK(message.find("settings.json") != std::string::npos);
}

TEST(connect_refuses_without_the_hook_program) {
    World w;
    fs::remove(w.hook);
    CHECK_THROWS(w.connections.connect(w.claude), SettingsError);
    CHECK(!fs::exists(w.home / L".claude"));
}

TEST(disconnect_with_nothing_connected_creates_nothing) {
    World w;
    for (const Tool *tool : allTools()) w.connections.disconnect(*tool);
    CHECK(!fs::exists(w.data));
    CHECK(!fs::exists(w.home));
}

TEST(an_unreadable_list_of_connections_is_not_passed_over) {
    World w;
    w.connections.connect(w.claude);
    HANDLE held = CreateFileW((w.data / L"connections.json").c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    REQUIRE(held != INVALID_HANDLE_VALUE);
    // The default file is still cleared, but a file remembered elsewhere may have been missed.
    CHECK_THROWS(w.connections.disconnect(w.claude), SettingsError);
    CHECK(get(w.home / L".claude" / L"settings.json").find("tapalight-hook") == std::string::npos);
    CHECK_THROWS(w.connections.connect(w.claude), SettingsError);
    CloseHandle(held);
}
