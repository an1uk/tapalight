// config.json: what the window saves, and what a hand edit can do to it.
#include <string>

#include "check.h"
#include "core/config.h"
#include "core/files.h"
#include "temp.h"

using namespace tl;

namespace {

bool same(const Config &a, const Config &b) {
    return a.clearMinutes == b.clearMinutes && a.looks.running == b.looks.running &&
           a.looks.attention == b.looks.attention && a.looks.done == b.looks.done && a.looks.failed == b.looks.failed;
}

Config load(const std::string &text) {
    TempDir dir;
    put(dir.path / L"config.json", text);
    return loadConfig(dir.path);
}

}  // namespace

TEST(round_trip) {
    TempDir dir;
    Config config;
    config.clearMinutes = 45;
    config.looks = {{2, 1, 2, 3}, {0, 4, 5, 6}, {2, 0xAB, 0xCD, 0xEF}, {0, 0, 0, 0}};
    saveConfig(dir.path / L"new", config);  // the folder need not exist yet
    CHECK(same(loadConfig(dir.path / L"new"), config));

    saveConfig(dir.path, Config{});
    const std::string text = get(dir.path / L"config.json");
    CHECK(text.find("\"ClearMinutes\": 2,") != std::string::npos);
    CHECK(text.find("\"Running\": {\n      \"Colour\": \"0000FF\",\n      \"Pulse\": false\n    }") != std::string::npos);
    CHECK(text.find("\"Attention\": {\n      \"Colour\": \"FF8000\",\n      \"Pulse\": true\n    }") != std::string::npos);
    CHECK(text.find("\"Done\"") < text.find("\"Failed\""));
}

TEST(missing_file_gives_defaults) {
    TempDir dir;
    CHECK(same(loadConfig(dir.path), Config{}));
    CHECK(same(loadConfig(dir.path / L"absent"), Config{}));
    CHECK(fs::is_empty(dir.path));
}

TEST(bad_colour_and_minutes_are_defaulted_or_clamped) {
    const auto minutes = [](const char *value) { return load(std::string("{\"ClearMinutes\":") + value + "}").clearMinutes; };
    CHECK(minutes("0") == 1);
    CHECK(minutes("-7") == 1);
    CHECK(minutes("9999") == 60);
    CHECK(minutes("99999999999999999999") == 60);
    CHECK(minutes("-99999999999999999999") == 1);
    CHECK(minutes("60") == 60);
    CHECK(minutes("2.5") == 2);
    CHECK(minutes("\"5\"") == 2);
    CHECK(minutes("null") == 2);

    for (const char *colour : {"\"\"", "\"12345\"", "\"1234567\"", "\"GG0000\"", "\"#00FF0\"", "\"-1FFFF\"", "255", "null"}) {
        const Config config = load(std::string("{\"Looks\":{\"Running\":{\"Colour\":") + colour + ",\"Pulse\":true}}}");
        CHECK(config.looks.running == Look{2, 0, 0, 255});  // the good field beside it is kept
    }
    const Config config = load(
        "{\"ClearMinutes\":5,\"Looks\":{\"Running\":{\"Colour\":\"a0b1c2\",\"Pulse\":1},\"Attention\":{\"Pulse\":\"no\"},"
        "\"Done\":7}}");
    CHECK(config.clearMinutes == 5);
    CHECK(config.looks.running == Look{0, 0xA0, 0xB1, 0xC2});
    CHECK(config.looks.attention == Looks{}.attention);
    CHECK(config.looks.done == Looks{}.done);
    CHECK(config.looks.failed == Looks{}.failed);
    CHECK(load("{\"Looks\":[]}").looks.running == Looks{}.running);
}

TEST(damaged_file_is_kept_aside) {
    for (const char *damaged : {"", "not json", "{\"ClearMinutes\":5,}", "[1]", "{\"ClearMinutes\":1,\"ClearMinutes\":2}"}) {
        TempDir dir;
        put(dir.path / L"config.damaged.json", "an older one");
        put(dir.path / L"config.json", damaged);
        CHECK(same(loadConfig(dir.path), Config{}));
        CHECK(!fs::exists(dir.path / L"config.json"));
        CHECK(get(dir.path / L"config.damaged.json") == damaged);
    }
}

TEST(a_byte_order_mark_from_an_editor_is_not_damage) {
    CHECK(load("\xEF\xBB\xBF{\"ClearMinutes\":9}").clearMinutes == 9);
}

TEST(an_unread_config_file_is_reported_and_never_overwritten) {
    TempDir dir;
    put(dir.path / L"config.json", "{\"ClearMinutes\":9}");
    HANDLE held = CreateFileW((dir.path / L"config.json").c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    REQUIRE(held != INVALID_HANDLE_VALUE);
    std::string problem;
    loadConfig(dir.path, &problem);
    CloseHandle(held);
    CHECK(problem.find("config.json") != std::string::npos);
    CHECK_THROWS(saveConfig(dir.path, Config{}), FileError);
    CHECK(get(dir.path / L"config.json") == "{\"ClearMinutes\":9}");
    // Reading it later does not lift the refusal: the defaults may still be in use.
    loadConfig(dir.path);
    CHECK_THROWS(saveConfig(dir.path, Config{}), FileError);
}

TEST(a_damaged_config_file_that_cannot_be_set_aside_is_reported_and_kept) {
    TempDir dir;
    fs::create_directories(dir.path / L"config.damaged.json" / L"in the way");
    put(dir.path / L"config.json", "not json");
    std::string problem;
    CHECK(same(loadConfig(dir.path, &problem), Config{}));
    CHECK(!problem.empty());
    CHECK_THROWS(saveConfig(dir.path, Config{}), FileError);
    CHECK(get(dir.path / L"config.json") == "not json");
}

TEST(a_readable_or_set_aside_config_file_reports_nothing) {
    for (const char *text : {"{}", "not json"}) {
        TempDir dir;
        put(dir.path / L"config.json", text);
        std::string problem;
        loadConfig(dir.path, &problem);
        CHECK(problem.empty());
        saveConfig(dir.path, Config{});
    }
}

TEST(a_config_file_that_cannot_be_read_is_left_alone) {
    TempDir dir;
    put(dir.path / L"config.json", "{\"ClearMinutes\":9}");
    HANDLE held = CreateFileW((dir.path / L"config.json").c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    REQUIRE(held != INVALID_HANDLE_VALUE);
    CHECK(same(loadConfig(dir.path), Config{}));
    CloseHandle(held);
    CHECK(get(dir.path / L"config.json") == "{\"ClearMinutes\":9}");
}
