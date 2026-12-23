// Every file these reach is in a temporary folder: the environment and the profile are pretended.
#include <chrono>
#include <string>

#include "app/connections.h"
#include "check.h"
#include "core/text.h"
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

TEST(looking_at_a_settings_file_does_not_shut_out_its_writer) {
    World w;
    w.connections.connect(w.claude);
    const fs::path file = w.home / L".claude" / L"settings.json";
    // Share modes are matched both ways: a read that succeeds beside this writer would have let it open too.
    HANDLE writer = CreateFileW(file.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                                OPEN_EXISTING, 0, nullptr);
    REQUIRE(writer != INVALID_HANDLE_VALUE);
    CHECK(w.connections.linkState(w.claude).first == Link::Connected);
    CloseHandle(writer);
}

TEST(a_settings_file_is_read_again_only_when_it_has_changed) {
    World w;
    w.connections.connect(w.claude);
    const fs::path file = w.home / L".claude" / L"settings.json";
    REQUIRE(w.connections.linkState(w.claude).first == Link::Connected);
    // Nobody can read it now; what was seen still holds, so it was not opened.
    HANDLE held = CreateFileW(file.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    REQUIRE(held != INVALID_HANDLE_VALUE);
    CHECK(w.connections.linkState(w.claude).first == Link::Connected);
    CloseHandle(held);

    put(file, "{}");  // another size
    CHECK(w.connections.linkState(w.claude).first == Link::NotConnected);

    const std::string ours = "{\"hooks\":{\"Stop\":[{\"hooks\":[{\"command\":\"tapalight-hook.exe\"}]}]}}";
    std::string other = ours;
    other.replace(other.find("tapalight"), 9, "otherlamp");
    put(file, ours);
    CHECK(w.connections.linkState(w.claude).first == Link::Connected);
    const auto at = fs::last_write_time(file);
    put(file, other);  // the same size, at another time
    fs::last_write_time(file, at + std::chrono::seconds(2));
    CHECK(w.connections.linkState(w.claude).first == Link::NotConnected);
}

TEST(disconnect_tries_every_settings_file_and_names_every_failure) {
    World w;
    const fs::path standard = w.home / L".claude" / L"settings.json", other = w.dir.path / L"elsewhere";
    w.connections.connect(w.claude);  // the default file is the remembered one, and is tried first
    w.claudeFolder = other.native();
    fs::create_directories(other);
    put(other / L"settings.json", get(standard));
    put(standard, "not json tapalight-hook");
    CHECK_THROWS(w.connections.disconnect(w.claude), SettingsError);
    CHECK(get(other / L"settings.json").find("tapalight-hook") == std::string::npos);

    put(other / L"settings.json", "also not json tapalight-hook");
    std::string message;
    try {
        w.connections.disconnect(w.claude);
    } catch (const SettingsError &e) {
        message = e.what();
    }
    CHECK(message.find(utf8(standard.native())) != std::string::npos);
    CHECK(message.find(utf8((other / L"settings.json").native())) != std::string::npos);
}
