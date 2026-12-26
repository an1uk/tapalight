// config.json: what the window saves, and what a hand edit can do to it.
#include <string>

#include "check.h"
#include "core/config.h"
#include "core/files.h"
#include "temp.h"
#include "tools/tool.h"

using namespace tl;

namespace {

bool same(const Config &a, const Config &b) {
    return a.clearMinutes == b.clearMinutes && a.looks.running == b.looks.running &&
           a.looks.attention == b.looks.attention && a.looks.done == b.looks.done && a.looks.failed == b.looks.failed &&
           a.keys == b.keys;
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
    CHECK(text.find("\"Running\": {\n      \"Colour\": \"0000FF\",\n      \"Pulse\": false,\n      \"Style\": \"Solid\"\n    }") != std::string::npos);
    CHECK(text.find("\"Attention\": {\n      \"Colour\": \"FF8000\",\n      \"Pulse\": true,\n      \"Style\": \"Pulse\"\n    }") != std::string::npos);
    CHECK(text.find("\"Done\"") < text.find("\"Failed\""));
}

TEST(Saved_layouts_keep_five_bindings_and_share_dictation) {
    TempDir dir;
    Config config;
    REQUIRE(useLayout(config, L"Review chats"));
    config.keys.left = {"switch-layout", "", ""};
    config.keys.turn = {"shortcuts", "Ctrl+Left", "Ctrl+Right"};
    config.keys.dictation.where = "last";
    const std::wstring name = L"Review & \u66f8";
    REQUIRE(saveLayout(config, name));
    CHECK(config.savedLayouts.at(name).dictation == Dictation{});
    CHECK(layoutNames(config).back() == name);
    saveConfig(dir.path, config);
    auto read = loadConfig(dir.path);
    CHECK(currentLayout(read) == name);
    CHECK(read.keys == config.keys && read.savedLayouts == config.savedLayouts);
    read.keys.middle.action = "copy";
    CHECK(currentLayout(read).empty());
    CHECK(!useLayout(read, L"Missing") && read.keys.middle.action == "copy");
    REQUIRE(useLayout(read, L"Multi-agent"));
    CHECK(currentLayout(read) == L"Multi-agent" && read.keys.dictation.where == "last");
    read.keys.dictation.where = "claude";
    REQUIRE(useLayout(read, name));
    config.keys.dictation.where = "claude";
    CHECK(read.keys == config.keys);
    CHECK(currentLayout(read) == name);
}

TEST(Saved_layout_names_are_limited_and_cannot_hide_built_in_choices) {
    Config config;
    CHECK(cleanName(L"  My\t\u202elayout\n ") == L"Mylayout");
    for (const auto &layout : layouts()) CHECK(!saveLayout(config, layout.name));
    for (const auto *name : {L"", L" ", L" Review", L"Name\t", L"a\u202eb", L"CUSTOM", L"multi-AGENT"})
        CHECK(!saveLayout(config, name));
    CHECK(!saveLayout(config, std::wstring(kNameLength + 1, L'x')));
    for (size_t i = 0; i < kMaxLayouts; ++i) CHECK(saveLayout(config, std::to_wstring(i)));
    CHECK(!saveLayout(config, L"Another"));
    config.keys.left.action = "copy";
    CHECK(saveLayout(config, L"0"));
    CHECK(config.savedLayouts.at(L"0").left.action == "copy");
    CHECK(config.savedLayouts.size() == kMaxLayouts);
}

TEST(A_saved_layout_never_overrides_the_active_keys_when_loading) {
    const auto config = load(R"({"SelectedLayout":"One","Layouts":{
        "multi-agent":{},"Custom":{},"Unusable":false,"One":{"Left":{"Action":"copy"}}}})");
    CHECK(config.savedLayouts.size() == 1);
    CHECK(config.savedLayouts.at(L"One").left.action == "copy");
    CHECK(config.keys == Keys{} && config.selectedLayout.empty());
    CHECK(currentLayout(config) == L"My keypad's own keys");
}

TEST(keys_round_trip_and_nothing_is_assigned_by_default) {
    TempDir dir;
    saveConfig(dir.path, Config{});
    CHECK(loadConfig(dir.path).keys == Keys{});
    for (const Binding &binding : {Keys{}.left, Keys{}.middle, Keys{}.right, Keys{}.press, Keys{}.turn})
        CHECK(binding == Binding{"own", "", ""});

    Config config;
    config.keys.left = {"open", "C:\\Users\\Zo\xC3\xAB\\\xE6\x9B\xB8\xE9\xA1\x9E \xF0\x9F\x8E\xB5\\\"notes\".txt", ""};
    config.keys.middle = {"ai-dictate", "", ""};
    config.keys.right = {"shortcut", "Ctrl+Shift+D", ""};
    config.keys.press = {"from-a-later-version", "kept", "too"};  // an id this version does not know
    config.keys.turn = {"shortcuts", "Ctrl+Left", "Ctrl+Right"};
    config.keys.dictation = {{{"claude", "F9"}, {"from-a-later-version", "F8"}}, {{"claude", "Ctrl+Space"}}, "last"};
    saveConfig(dir.path, config);
    CHECK(same(loadConfig(dir.path), config));

    const std::string text = get(dir.path / L"config.json");
    CHECK(text.find("\"Middle\": {\n      \"Action\": \"ai-dictate\",\n      \"Value\": \"\",\n      \"Value2\": \"\"\n    }") !=
          std::string::npos);
    CHECK(text.find("\"Dictation\": {\n      \"Apps\": {\n        \"claude\": \"F9\",\n"
                    "        \"from-a-later-version\": \"F8\"\n      },\n      \"Terminals\": {\n"
                    "        \"claude\": \"Ctrl+Space\"\n      },\n      \"Where\": \"last\"\n    }") != std::string::npos);
}

TEST(a_config_file_of_0_2_0_leaves_every_control_its_own_function) {
    const Config config = load("{\"ClearMinutes\":9,\"Looks\":{\"Running\":{\"Colour\":\"010203\",\"Pulse\":true}}}");
    CHECK(config.clearMinutes == 9);
    CHECK(config.looks.running == Look{2, 1, 2, 3});
    CHECK(config.keys == Keys{});
    CHECK(config.keys.dictation == Dictation{{}, {}, "attention"});
}

TEST(a_config_file_of_0_3_0_keeps_every_choice) {
    const auto key = [](const std::string &action) {
        return "{\"Action\":\"" + action + "\",\"Value\":\"\",\"Value2\":\"\"}";
    };
    const Keys keys = load("{\"Keys\":{\"Left\":" + key("ai-claude") + ",\"Middle\":" + key("ai-codex") + ",\"Right\":" +
                           key("ai-new-claude") + ",\"Press\":" + key("ai-new-codex") + ",\"Turn\":" + key("sessions") +
                           ",\"Dictation\":{\"Claude\":\"F9\",\"Codex\":\"Ctrl+Alt+M\",\"Terminal\":\"Ctrl+Space\"," +
                           "\"Where\":\"codex\"}}}").keys;
    CHECK(keys.left == Binding{"ai-open", "claude", ""});
    CHECK(keys.middle == Binding{"ai-open", "codex", ""});
    CHECK(keys.right == Binding{"ai-new", "claude", ""});
    CHECK(keys.press == Binding{"ai-new", "codex", ""});
    CHECK(keys.turn == Binding{"sessions", "", ""});
    CHECK(keys.dictation == Dictation{{{"claude", "F9"}, {"codex", "Ctrl+Alt+M"}}, {{"claude", "Ctrl+Space"}}, "codex"});
    TempDir dir;
    Config config;
    config.keys = keys;
    saveConfig(dir.path, config);
    CHECK(loadConfig(dir.path).keys == keys);

    // What was not changed there is not kept as if it had been. What cannot be used stays so.
    CHECK(load("{\"Keys\":{\"Dictation\":{\"Claude\":\"RightCtrl\",\"Codex\":\"Ctrl+Shift+D\",\"Terminal\":\"Space\","
               "\"Where\":\"attention\"}}}").keys == Keys{});
    CHECK(load("{\"Keys\":{\"Dictation\":{\"Codex\":\"\"}}}").keys.dictation.apps.at("codex").empty());
}

TEST(shortcuts_of_the_tools) {
    const Tool &claude = *findTool("claude"), &codex = *findTool("codex");
    Dictation dictation;
    CHECK(shortcutOf(dictation, claude, false) == "RightCtrl");
    CHECK(shortcutOf(dictation, codex, false) == "Ctrl+Shift+D");
    CHECK(shortcutOf(dictation, claude, true) == "Space");
    CHECK(shortcutOf(dictation, codex, true).empty());
    setShortcut(dictation, "claude", false, "F9");
    CHECK(shortcutOf(dictation, claude, false) == "F9");
    CHECK(shortcutOf(dictation, claude, true) == "Space");
    setShortcut(dictation, "claude", false, "RightCtrl");  // its own again
    CHECK(dictation == Dictation{});
}

TEST(shortcuts_equal_to_the_tools_own_or_of_a_wrong_kind_are_not_kept) {
    const Dictation dictation = load("{\"Keys\":{\"Dictation\":{\"Apps\":{\"claude\":\"RightCtrl\",\"codex\":7,\"other\":\"F9\"},"
                                     "\"Terminals\":[\"Space\"],\"Where\":\"last\"}}}").keys.dictation;
    CHECK(dictation == Dictation{{{"other", "F9"}}, {}, "last"});
}

TEST(a_bad_member_of_the_keys_takes_its_default_alone) {
    for (const char *keys : {"[]", "null", "\"own\"", "7", "{}"})
        CHECK(load(std::string("{\"Keys\":") + keys + "}").keys == Keys{});

    for (const char *bad : {"5", "null", "true", "[\"open\"]", "{\"Action\":\"open\"}"}) {
        const std::string b = bad;
        const Keys keys = load("{\"Keys\":{\"Left\":{\"Action\":" + b + ",\"Value\":\"v\",\"Value2\":\"w\"}," +
                               "\"Middle\":{\"Action\":\"open\",\"Value\":" + b + ",\"Value2\":\"w\"}," +
                               "\"Right\":{\"Action\":\"open\",\"Value\":\"v\",\"Value2\":" + b + "}," +
                               "\"Turn\":{\"Action\":\"scroll\"}," +
                               "\"Dictation\":{\"Claude\":" + b + ",\"Codex\":\"F9\",\"Terminal\":" + b +
                               ",\"Where\":" + b + "}}}").keys;
        CHECK(keys.left == Binding{"own", "v", "w"});
        CHECK(keys.middle == Binding{"open", "", "w"});
        CHECK(keys.right == Binding{"open", "v", ""});
        CHECK(keys.press == Binding{});  // not there at all
        CHECK(keys.turn == Binding{"scroll", "", ""});
        CHECK(keys.dictation == Dictation{{{"codex", "F9"}}, {}, "attention"});
    }
    const Keys keys = load("{\"Keys\":{\"Left\":\"open\",\"Right\":{\"Action\":\"open\"},\"Dictation\":[]}}").keys;
    CHECK(keys.left == Binding{});
    CHECK(keys.right.action == "open");
    CHECK(keys.dictation == Dictation{});
}

TEST(where_to_dictate_is_kept_even_if_this_version_does_not_know_it) {
    const auto where = [](const std::string &value) {
        return load("{\"Keys\":{\"Dictation\":{\"Where\":\"" + value + "\"}}}").keys.dictation.where;
    };
    for (const char *value : {"attention", "last", "claude", "codex", "from-a-later-version"}) CHECK(where(value) == value);
    TempDir dir;
    Config config;
    config.keys.dictation.where = "from-a-later-version";
    saveConfig(dir.path, config);
    CHECK(same(loadConfig(dir.path), config));
}

TEST(a_string_of_the_keys_longer_than_2000_bytes_reads_as_absent) {
    const std::string most(2000, 'x'), over(2001, 'x');
    const auto keys = [](const std::string &text) {
        return load("{\"Keys\":{\"Left\":{\"Action\":\"" + text + "\",\"Value\":\"" + text + "\",\"Value2\":\"" + text +
                    "\"},\"Dictation\":{\"Codex\":\"" + text + "\"}}}").keys;
    };
    CHECK(keys(most).left == Binding{most, most, most});
    CHECK(keys(most).dictation.apps.at("codex") == most);
    CHECK(keys(over) == Keys{});
}

namespace {

Keys keysOf(const char *left, const char *middle, const char *right, const char *press, const char *turn) {
    Keys keys;
    keys.left.action = left;
    keys.middle.action = middle;
    keys.right.action = right;
    keys.press.action = press;
    keys.turn.action = turn;
    return keys;
}

}  // namespace

TEST(the_layout_offered_is_what_vibe_coding_keypads_do) {
    REQUIRE(!layouts().empty());
    const Layout &offered = layouts().front();
    CHECK(offered.id == "vibe");
    CHECK(offered.name == std::wstring(L"Vibe coding (recommended)"));
    CHECK(offered.keys == keysOf("ai-accept", "ai-dictate", "ai-stop", "ai-attention", "scroll"));
}

TEST(review_changes_only_the_dial_press_and_the_old_layouts_are_still_there) {
    REQUIRE(layouts().size() == 5);
    CHECK(layouts()[1].id == "review" && layouts()[1].name == std::wstring(L"Review chats"));
    CHECK(layouts()[1].keys == keysOf("ai-accept", "ai-dictate", "ai-stop", "ai-review", "scroll"));
    CHECK(layouts()[2].id == "sessions" && layouts()[2].name == std::wstring(L"Sessions and volume"));
    CHECK(layouts()[2].keys == keysOf("ai-attention", "ai-dictate", "ai-stop", "media-mute", "volume"));
    CHECK(layouts()[3].id == "multi" && layouts()[3].name == std::wstring(L"Multi-agent"));
    CHECK(layouts()[3].keys == keysOf("ai-slot-a", "ai-slot-b", "ai-stop", "ai-choose", "scroll"));
    CHECK(layouts()[4].id == "own" && layouts()[4].name == std::wstring(L"My keypad's own keys"));
    CHECK(layouts()[4].keys == Keys{});
}

TEST(a_layout_is_found_by_its_id) {
    for (const Layout &layout : layouts()) CHECK(findLayout(layout.id) == &layout);
    CHECK(!findLayout("") && !findLayout("Vibe") && !findLayout("custom"));
}

TEST(the_layout_in_force_is_worked_out_from_the_five_actions) {
    for (const Layout &layout : layouts()) {
        CHECK(layoutOf(layout.keys) == &layout);
        Keys keys = layout.keys;  // the shortcuts for dictation are not part of a layout
        keys.dictation.where = "last";
        keys.dictation.apps["codex"] = "Ctrl+Shift+E";
        CHECK(layoutOf(keys) == &layout);
    }
}

TEST(keys_of_the_users_own_choice_are_no_layout) {
    for (const Layout &layout : layouts())
        for (Binding Keys::*control : {&Keys::left, &Keys::middle, &Keys::right, &Keys::press, &Keys::turn}) {
            Keys keys = layout.keys;
            (keys.*control).action = "none";
            CHECK(!layoutOf(keys));
            keys = layout.keys;
            (keys.*control).value = "something";  // an action that was told more is another one
            CHECK(!layoutOf(keys));
        }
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

TEST(the_alert_is_off_until_it_is_chosen_and_is_kept) {
    CHECK(Config{}.alert == AlertWhen::Off && !Config{}.alertSound);
    CHECK(load("{\"Alert\":\"away\"}").alert == AlertWhen::Away);
    CHECK(load("{\"Alert\":\"always\",\"AlertSound\":true}").alert == AlertWhen::Always);
    CHECK(load("{\"Alert\":\"always\",\"AlertSound\":true}").alertSound);
    for (const char *bad : {"{\"Alert\":\"loudly\"}", "{\"Alert\":1,\"AlertSound\":\"yes\"}"}) {
        CHECK(load(bad).alert == AlertWhen::Off);
        CHECK(!load(bad).alertSound);
    }
    for (const AlertWhen when : {AlertWhen::Off, AlertWhen::Away, AlertWhen::Always}) {
        TempDir dir;
        Config config;
        config.alert = when;
        config.alertSound = when != AlertWhen::Off;
        saveConfig(dir.path, config);
        CHECK(loadConfig(dir.path).alert == when);
        CHECK(loadConfig(dir.path).alertSound == config.alertSound);
    }
}
