// The words of the window and the tray, one test for each thing they can say.
#include <string>

#include "app/labels.h"
#include "check.h"
#include "other_tools.h"

using namespace tl;

TEST(tool_row_connected_and_heard) {
    CHECK(tool_row_text(Link::Connected, "", 3.9) == L"Connected, last event 3 s ago");
    CHECK(tool_row_text(Link::Connected, "", 0.0) == L"Connected, last event 0 s ago");
}

TEST(tool_row_connected_nothing_heard) {
    CHECK(tool_row_text(Link::Connected, "", std::nullopt) == L"Connected, nothing heard yet");
}

TEST(tool_row_not_connected_even_if_heard) {
    CHECK(tool_row_text(Link::NotConnected, "", std::nullopt) == L"Not connected");
    CHECK(tool_row_text(Link::NotConnected, "", 5.0) == L"Not connected");
}

TEST(tool_row_problem) {
    CHECK(tool_row_text(Link::Problem, "C:\\caf\xC3\xA9\\hooks.json is not JSON.", 5.0) ==
          L"Problem: C:\\caf\u00E9\\hooks.json is not JSON.");
}

TEST(keypad_line_each_answer) {
    CHECK(keypad_line_text(std::nullopt, false) == L"Keypad: checking\u2026");
    CHECK(keypad_line_text(Keypad::Connected, false) == L"Keypad: connected");
    CHECK(keypad_line_text(Keypad::NotFound, false) == L"Keypad: not found");
    CHECK(keypad_line_text(Keypad::MoreThanOne, false) == L"Keypad: more than one");
    CHECK(keypad_line_text(Keypad::Untested, false) == L"Keypad: untested firmware");
    CHECK(keypad_line_text(Keypad::Error, false) == L"Keypad: not answering");
}

TEST(keypad_line_restore_owed) {
    CHECK(keypad_line_text(Keypad::Connected, true) == L"Keypad: restore owed");
    CHECK(keypad_line_text(std::nullopt, true) == L"Keypad: restore owed");
    CHECK(keypad_line_text(Keypad::NotFound, true) == L"Keypad: not found, restore owed");
    CHECK(keypad_line_text(Keypad::MoreThanOne, true) == L"Keypad: more than one, restore owed");
}

TEST(tray_tooltip_each_status) {
    CHECK(tray_tooltip_text(Status::Idle, false, std::nullopt) == L"Tapalight: Idle");
    CHECK(tray_tooltip_text(Status::Running, false, std::nullopt) == L"Tapalight: Working");
    CHECK(tray_tooltip_text(Status::Attention, false, std::nullopt) == L"Tapalight: Needs you");
    CHECK(tray_tooltip_text(Status::Done, false, std::nullopt) == L"Tapalight: Finished");
    CHECK(tray_tooltip_text(Status::Failed, false, std::nullopt) == L"Tapalight: Failed");
}

TEST(tray_tooltip_paused) {
    CHECK(tray_tooltip_text(Status::Running, true, std::nullopt) == L"Tapalight: Paused");
}

TEST(tray_tooltip_problem_comes_first) {
    CHECK(tray_tooltip_text(Status::Running, true, "No FiiO KB1 found.") == L"Tapalight: No FiiO KB1 found.");
}

TEST(tray_tooltip_is_cut_to_127_without_splitting_a_pair) {
    CHECK(tray_tooltip_text(Status::Idle, false, std::string(300, 'x')).size() == 127);
    // "Tapalight: " is 11 units, so the pair after 115 more would straddle the limit.
    const std::wstring cut = tray_tooltip_text(Status::Idle, false, std::string(115, 'x') + "\xF0\x9F\x98\x80");
    CHECK(cut.size() == 126);
    CHECK(cut.back() == L'x');
}

TEST(shown_text_takes_bytes_that_are_not_utf8_as_single_characters) {
    CHECK(shown_text("\xE9t\xE9") == L"\u00E9t\u00E9");
}

TEST(window_problem_nothing) {
    CHECK(window_problem_text("", {}, {}).empty());
}

TEST(window_problem_lists_each_with_its_tool) {
    CHECK(window_problem_text("The settings could not be saved.", {"No FiiO KB1 found."},
                              {{L"Claude Code", "a.json is bad."}, {L"Codex", "b.json is bad."}}) ==
          L"The settings could not be saved.\r\n\r\nNo FiiO KB1 found.\r\n\r\nClaude Code: a.json is bad."
          L"\r\n\r\nCodex: b.json is bad.");
}

TEST(window_problem_says_each_thing_once) {
    CHECK(window_problem_text("a.json is bad.", {}, {{L"Claude Code", "a.json is bad."}}) ==
          L"Claude Code: a.json is bad.");
    CHECK(window_problem_text("Same.", {"Same."}, {}) == L"Same.");
    CHECK(window_problem_text("", {"No keypad.", "No keypad.", "F19 is taken."}, {}) ==
          L"No keypad.\r\n\r\nF19 is taken.");
}

TEST(action_text_has_the_group_first) {
    CHECK(action_text(findAction("own", Kind::Key)) == L"Keep its own function");
    CHECK(action_text(findAction("ai-stop", Kind::Key)) == L"AI: Stop or reject (Esc)");
    CHECK(action_text(findAction("scroll", Kind::Turn)) == L"Keyboard: Scroll");
}

TEST(chosen_text_says_which_app_an_action_is_for) {
    const Action &open = findAction("ai-open", Kind::Key), &copy = findAction("copy", Kind::Key);
    CHECK(chosen_text(open, {"ai-open", "codex", ""}) == L"AI: Open an AI app: Codex");
    CHECK(chosen_text(open, {"ai-open", "claude", ""}) == L"AI: Open an AI app: Claude");
    CHECK(chosen_text(open, {"ai-open", "from-a-later-version", ""}) == L"AI: Open an AI app");
    CHECK(chosen_text(copy, {"copy", "codex", ""}) == L"Keyboard: Copy");
}

TEST(cap_text_is_what_a_keycap_has_room_for) {
    const Action &shortcut = findAction("shortcut", Kind::Key);
    CHECK(cap_text(findAction("ai-accept", Kind::Key), {"ai-accept", "", ""}) == L"Accept");
    CHECK(cap_text(findAction("ai-choose", Kind::Key), {}) == L"Chats");
    CHECK(cap_text(findAction("ai-review-waiting", Kind::Key), {}) == L"Waits");
    CHECK(cap_name(L"Dial press", findAction("ai-review-waiting", Kind::Key), {}) == L"Dial press: Review waiting chats");
    CHECK(cap_text(findAction("copy", Kind::Key), {"copy", "", ""}) == L"Copy");
    CHECK(cap_text(findAction("own", Kind::Turn), {}) == L"Its own");
    CHECK(cap_text(shortcut, {"shortcut", "Ctrl+K", ""}) == L"Ctrl+K");  // which says more than "Shortcut"
    CHECK(cap_text(shortcut, {"shortcut", "", ""}) == L"Shortcut");
    CHECK(cap_text(findAction("shortcuts", Kind::Turn), {"shortcuts", "Ctrl+Minus", "Ctrl+Plus"}) == L"Shortcuts");
}

TEST(cap_name_tells_a_screen_reader_which_control_does_what) {
    CHECK(cap_name(L"Left key", findAction("ai-accept", Kind::Key), {"ai-accept", "", ""}) ==
          L"Left key: Accept or send (Enter)");
    CHECK(cap_name(L"Dial press", findAction("ai-open", Kind::Key), {"ai-open", "codex", ""}) ==
          L"Dial press: Open an AI app: Codex");
    CHECK(cap_name(L"Right key", findAction("shortcut", Kind::Key), {"shortcut", "Ctrl+K", ""}) ==
          L"Right key: A shortcut of your own: Ctrl+K");
    CHECK(cap_name(L"Dial turn", findAction("own", Kind::Turn), {}) == L"Dial turn: Keep its own function");
}

TEST(pressed_text_names_each_control) {
    CHECK(pressed_text(0) == L"That was the right key.");
    CHECK(pressed_text(1) == L"That was the middle key.");
    CHECK(pressed_text(2) == L"That was the left key.");
    CHECK(pressed_text(3) == L"That was the dial, pressed.");
    CHECK(pressed_text(4) == L"That was the dial, turned left.");
    CHECK(pressed_text(5) == L"That was the dial, turned right.");
    CHECK(pressed_text(6).empty());
}

TEST(shortcut_problem_refuses_what_could_not_be_sent) {
    CHECK(shortcut_problem("Ctrl+Shift+D", false).empty());
    CHECK(shortcut_problem("Enter", false).empty());
    for (const char *text : {"", "  ", "+", "Ctrl+", "F19", "hello"}) CHECK(!shortcut_problem(text, false).empty());
    CHECK(shortcut_problem("RightCtrl", true).empty());
    CHECK(!shortcut_problem("Ctrl+Enter", true).empty());
}

TEST(shortcut_warning_is_about_enter_only) {
    CHECK(shortcut_warning("ctrl+enter") == L"Enter can approve something you have not read.");
    CHECK(shortcut_warning("Ctrl+D").empty());
    CHECK(shortcut_warning("nonsense").empty());
}

TEST(typed_target_loses_the_quotes_of_a_copied_path) {
    CHECK(typed_target(L"  \"C:\\caf\u00E9 x\\a.exe\" ") == "C:\\caf\xC3\xA9 x\\a.exe");
    CHECK(typed_target(L"https://example.com/") == "https://example.com/");
    CHECK(typed_target(L"\"").size() == 1);
    CHECK(typed_target(L" ").empty());
}

TEST(target_problem_takes_whole_paths_and_web_pages_only) {
    for (const char *text : {"C:\\a b\\c.exe", "\\\\server\\share", "http://example.com", "HTTPS://example.com"})
        CHECK(target_problem(text).empty());
    for (const char *text : {"", "notepad", "www.example.com", "javascript:x", "file:///c:/x", "a\"b"})
        CHECK(!target_problem(text).empty());
    CHECK(target_problem("C:\\" + std::string(1997, 'x')).empty());
    CHECK(!target_problem("C:\\" + std::string(1998, 'x')).empty());  // config.json would lose it
}

TEST(menu_text_doubles_ampersands) {
    CHECK(menu_text("C:\\R&D\\x.json") == L"C:\\R&&D\\x.json");
}

TEST(menu_text_shortens_in_the_middle) {
    const std::wstring cut = menu_text("start " + std::string(300, 'x') + " the reason");
    CHECK(cut.size() == 80);
    CHECK(cut.starts_with(L"start "));
    CHECK(cut.ends_with(L" the reason"));
    CHECK(cut.find(L'\u2026') != std::wstring::npos);
    CHECK(menu_text(std::string(80, 'y')) == std::wstring(80, L'y'));
}

TEST(menu_text_does_not_split_a_pair) {
    std::string long_text;
    for (int i = 0; i < 100; i++) long_text += "\xF0\x9F\x98\x80";
    for (const std::string &text : {long_text, "a" + long_text}) {
        const std::wstring cut = menu_text(text);
        for (size_t i = 0; i < cut.size(); i++) {
            if (cut[i] >= 0xD800 && cut[i] <= 0xDBFF) CHECK(i + 1 < cut.size() && cut[i + 1] >= 0xDC00 && cut[i + 1] <= 0xDFFF);
            if (cut[i] >= 0xDC00 && cut[i] <= 0xDFFF) CHECK(i > 0 && cut[i - 1] >= 0xD800 && cut[i - 1] <= 0xDBFF);
        }
    }
}

TEST(listed_order_is_connected_first_then_by_name) {
    using Order = std::vector<size_t>;
    CHECK(listed_order({}).empty());
    CHECK(listed_order({{false, L"pear"}, {true, L"Zebra"}, {false, L"Apple"}, {true, L"ant"}}) == Order{3, 1, 2, 0});
    CHECK(listed_order({{false, L"Same"}, {false, L"same"}, {false, L"Same"}}) == Order{0, 1, 2});
}

TEST(app_name_tells_two_tools_with_one_app_apart) {
    const HookTool hooks[] = {{"one", {}, {}}, {"two", {}, {}}, {"three", {}, {}}, {"bare", {}, {}}};
    const AiApp shared{.name = L"Studio", .programs = {}}, alone{.name = L"Alone", .programs = {}};
    Tool one = toolWith(hooks[0], &shared), two = toolWith(hooks[1], &shared);
    const Tool three = toolWith(hooks[2], &alone), bare = toolWith(hooks[3]);
    one.name = L"One";
    two.name = L"Two";
    const OtherTools all({&one, &two, &three, &bare});
    CHECK(app_name(one) == L"Studio (One)");
    CHECK(app_name(two) == L"Studio (Two)");
    CHECK(app_name(three) == L"Alone");
}

TEST(Why_the_keypad_cannot_send_a_shortcut_itself) {
    const auto why = [](const char *text) {
        return real_key_problem(text, [](uint16_t key) { return simulatedScanCode(false, key); });
    };
    for (const char *good : {"RightCtrl", "Space", "Ctrl+Shift+D", "F9"}) CHECK(why(good).empty());
    CHECK(why("Ctrl+A+B") == L"The keypad has to send this one itself, and it can send only one key besides Ctrl, "
                             L"Shift, Alt and Win.");
    CHECK(why("Ctrl+F13") == L"The keypad has to send this one itself, and it cannot send that key.");
}

TEST(picker_row_says_which_chat_it_is_and_how_long_it_has_waited) {
    SessionInfo chat{.tool = "claude", .session = "1", .status = Status::Attention, .seen = 0, .since = 1000,
                     .asked = 1000, .folder = "Tapalight"};
    const auto state = [&](double now) { return picker_row(chat, now).state; };
    CHECK(picker_row(chat, 1000).tool == findTool("claude")->name);
    CHECK(picker_row(chat, 1000).folder == L"Tapalight");
    CHECK(state(990) == L"Needs you, under 1 min");
    CHECK(state(1059) == L"Needs you, under 1 min");
    CHECK(state(1060) == L"Needs you, 1 min");
    CHECK(state(1190) == L"Needs you, 3 min");
    CHECK(state(1000 + 7199) == L"Needs you, 1 h");
    CHECK(state(1000 + 7200) == L"Needs you, 2 h");
    for (const auto &[status, words] : {std::pair{Status::Done, L"Finished"}, {Status::Failed, L"Failed"},
                                        {Status::Running, L"Working"}}) {
        chat.status = status;
        CHECK(state(1190) == words);
    }
    chat.folder.clear();
    CHECK(picker_row(chat, 1000).folder == L"folder not known");
    chat.tool = "of-a-later-version";
    CHECK(picker_row(chat, 1000).tool == L"of-a-later-version");
}

TEST(picker_shows_the_visible_request_count_and_what_a_press_can_open) {
    SessionInfo chat{.tool = "claude", .session = "private", .status = Status::Attention, .seen = 0,
                     .requests = {{0, 1}}};
    CHECK(picker_row(chat, 90).state == L"1 permission request, 1 min");
    CHECK(picker_row(chat, 90).destination == L"Waiting list");
    chat.requests.push_back({60, 2});
    chat.host = "local_host";
    CHECK(picker_row(chat, 90).state == L"2 permission requests, 1 min");
    chat.requests.back().question = true;
    CHECK(picker_row(chat, 90).state == L"1 question, 1 permission request, 1 min");
    chat.requests.front().question = true;
    CHECK(picker_row(chat, 90).state == L"2 questions, 1 min");
    chat.requests.pop_back();
    CHECK(picker_row(chat, 90).state == L"1 question, 1 min");
    CHECK(picker_row(chat, 90).destination == L"Chat link");
    CHECK(picker_row(chat, 90, "claude://code/continue?session=local_host").destination == L"Link failed");
    CHECK(picker_row(chat, 90, "claude://code/continue?session=local_other").destination == L"Chat link");
    chat.host = "bad/id";
    chat.status = Status::Running;
    CHECK(picker_row(chat, 90).state == L"Working");
    CHECK(picker_row(chat, 90).destination == L"Check tab");
}

TEST(picker_letters_stay_with_the_chat_across_reordering_arrivals_and_departures) {
    PickerLabels labels;
    SessionInfo a{.tool = "codex", .session = "secret-a", .status = Status::Running, .seen = 1, .folder = "api"};
    SessionInfo b = a, c = a, other = a;
    b.session = "secret-b";
    c.session = "secret-c";
    other.tool = "claude";
    b.folder = "a\xE2\x80\xAE" "pi";  // the same visible name
    auto lines = labels.rows({{a, b, other}});
    REQUIRE(lines.size() == 3);
    CHECK(lines[0].folder == L"[A] api");
    CHECK(lines[1].folder == L"[B] api");
    CHECK(lines[2].folder == L"api");
    CHECK(picker_title(lines, 1, true).find(L"secret") == std::wstring::npos);
    CHECK(picker_title(lines, 1, false) == L"AI sessions");
    lines = labels.rows({{c, b, a}});
    CHECK(lines[0].folder == L"[C] api");
    CHECK(lines[1].folder == L"[B] api");
    CHECK(lines[2].folder == L"[A] api");
    CHECK(labels.rows({{b}}).front().folder == L"api");
    lines = labels.rows({{b, c}});
    CHECK(lines[0].folder == L"[B] api");
    CHECK(lines[1].folder == L"[A] api");
}

TEST(review_waiting_chats_keeps_letters_reserved_for_running_chats) {
    PickerLabels labels;
    Picker picker;
    SessionInfo a{.tool = "codex", .session = "a", .status = Status::Running, .seen = 1, .since = 1, .folder = "api"};
    SessionInfo b = a, c = a, d = a;
    b.session = "b";
    b.since = 2;
    c.session = "c";
    d.session = "d";
    c.status = d.status = Status::Attention;
    c.asked = 3;
    d.asked = 4;
    picker.open({a, b, c, d}, 20);
    auto lines = labels.rows(picker.view(20));
    REQUIRE(lines.size() == 4);
    CHECK(lines[2].folder == L"[C] api");  // b
    CHECK(lines[3].folder == L"[D] api");  // a

    picker.open({a, b, c, d}, 21, {}, true);
    lines = labels.rows(picker.view(21));
    REQUIRE(lines.size() == 2);
    CHECK(lines[0].folder == L"[A] api");
    CHECK(lines[1].folder == L"[B] api");
    a.since = 22;  // a moves ahead of b while both are hidden
    SessionInfo e = c;
    e.session = "e";
    picker.refresh({a, b, c, d, e});
    lines = labels.rows(picker.view(22));
    REQUIRE(lines.size() == 3);
    CHECK(lines[2].folder == L"[E] api");

    picker.open({a, b, c, d, e}, 23);
    lines = labels.rows(picker.view(23));
    REQUIRE(lines.size() == 5);
    CHECK(lines[3].folder == L"[D] api");  // a
    CHECK(lines[4].folder == L"[C] api");  // b
}

TEST(picker_letters_extend_past_Z_and_work_without_a_folder) {
    PickerView view;
    for (int i = 0; i < 28; i++) view.rows.push_back({"codex", std::to_string(i), Status::Running, 0});
    const auto lines = PickerLabels{}.rows(view);
    CHECK(lines[25].folder == L"[Z] folder not known");
    CHECK(lines[26].folder == L"[AA] folder not known");
    CHECK(lines[27].folder == L"[AB] folder not known");
}

TEST(what_any_program_may_have_sent_cannot_mislead) {
    SessionInfo chat{.tool = "Press Enter\nnow", .session = "1", .status = Status::Done, .seen = 0};
    CHECK(picker_row(chat, 0).tool == L"unknown tool");
    CHECK(alert_text({chat}) == L"An AI session needs you.");
    chat.tool = std::string(41, 'a');
    CHECK(picker_row(chat, 0).tool == L"unknown tool");
    chat.folder = "a\xE2\x80\xAE" "b\xE2\x81\xA6" "c\xE2\x80\x8F\xD8\x9C\xC2\x85\xE2\x80\xA8";  // that turn the text around
    CHECK(picker_row(chat, 0).folder == L"abc");
    chat.folder = "\xD7\xA9\xD7\x9C";  // letters written from right to left
    CHECK(picker_row(chat, 0).folder == L"\x5E9\x5DC");
    chat.folder = "\xE2\x80\xAE";
    CHECK(picker_row(chat, 0).folder == L"folder not known");
}

TEST(only_a_pretended_list_puts_chat_details_in_its_window_title) {
    const std::vector<PickerRow> rows{{L"Codex", L"Secret", L"Working"}, {L"Claude Code", L"Other", L"Finished"}};
    CHECK(picker_title(rows, 1, false) == L"AI sessions");
    CHECK(picker_title(rows, 1, true) == L"  Codex, Secret, Working\n> Claude Code, Other, Finished");
}

TEST(the_picker_names_only_the_highlighted_row_for_screen_readers) {
    const std::vector<PickerRow> rows{{L"Codex", L"Secret", L"Working", L"Chat link"},
                                      {L"Claude Code", L"[B] api", L"2 permission requests, 1 min", L"Waiting list"}};
    CHECK(picker_selection(rows, 1) == L"2 of 2, Claude Code, [B] api, 2 permission requests, 1 min, Waiting list");
    CHECK(picker_selection(rows, 0) == L"1 of 2, Codex, Secret, Working, Chat link");
    CHECK(picker_selection({}, 0).empty());
}

TEST(picker_first_keeps_the_chosen_row_in_sight) {
    CHECK(picker_first(2, 8) == 0);
    CHECK(picker_first(0, 8) == 0);
    CHECK(picker_first(7, 8) == 0);
    CHECK(picker_first(9, 8) == 2);
    CHECK(picker_first(11, 8) == 4);
}

TEST(alert_text_names_the_tool_and_never_the_folder) {
    const SessionInfo one{.tool = "claude", .session = "1", .status = Status::Attention, .seen = 0, .folder = "Secret"};
    CHECK(alert_text({one}) == L"Claude Code needs you.");
    CHECK(alert_text({one, one, one}) == L"3 AI sessions need you.");
}

TEST(tray_counts_chats_not_requests_and_escapes_menu_shortcuts) {
    const SessionInfo ask{.tool = "codex", .session = "1", .status = Status::Attention, .seen = 0,
                          .folder = "R&D\tproject", .requests = {{0, 1}, {0, 2, true}}};
    CHECK(tray_counts({}).empty());
    CHECK(tray_counts({ask})[0].second == L"1 chat needs you");
    const auto counts = tray_counts({{"claude", "work", Status::Running, 1}, ask, ask,
                                     {"claude", "done", Status::Done, 1}, {"codex", "failed", Status::Failed, 1}});
    REQUIRE(counts.size() == 4);
    CHECK(counts[0].second == L"2 chats need you" && counts[1].second == L"1 working");
    CHECK(counts[2].second == L"1 finished" && counts[3].second == L"1 failed");
    const auto row = picker_row(ask, 120);
    CHECK(tray_chat(row, true) == L"Codex  R&&Dproject\t1 question, 1 permission request, 2 min  \u00b7  Chat link");
    CHECK(tray_chat(row, false).find(L"Chat link") == std::wstring::npos);
}

TEST(The_named_permission_keeps_its_original_age_and_the_chat_keeps_its_destination) {
    SessionInfo chat{.tool = "codex", .session = "abc", .status = Status::Attention, .seen = 9, .since = 320,
                     .folder = "api", .requests = {{320, 8, false, "Bash", 10}}, .nickname = L"  R&D\u202e\t "};
    const auto row = picker_row(chat, 330);
    CHECK(row.folder == L"R&D" && row.destination == L"Chat link");
    CHECK(row.state == L"Bash permission, 5 min");
    auto &request = chat.requests.front();
    CHECK(tray_request(row, request, 330) == L"Codex  R&&D  Bash permission #8  \u00b7  5 min");
    const PickerOption choice{.command = PickerCommand::Remind, .reminder = Reminder::FiveMinutes, .request = request};
    CHECK(option_row(choice, 3610).state == L"Bash permission #8  \u00b7  1 h");
    chat.nickname.clear();
    CHECK(picker_row(chat, 330).folder == L"api");
    for (const auto *name : {"Bash args", "x\ty", "x&y", "C:\\dir", "a/b", "x\nprompt"}) {
        request.toolName = name;
        CHECK(picker_row(chat, 330).state == L"1 permission request, under 1 min");
        CHECK(tray_request(row, request, 330) == L"Codex  R&&D  Permission #8  \u00b7  5 min");
    }
    request.toolName.assign(81, 'a');
    CHECK(tray_request(row, request, 330) == L"Codex  R&&D  Permission #8  \u00b7  5 min");
}

TEST(Quiet_requests_keep_their_identity_and_destination_without_counting_as_work) {
    const SessionInfo quiet{.tool = "claude", .session = "chat", .status = Status::Running, .seen = 0,
                            .folder = "R&D", .muted = {{310, 5, true}}, .slot = ChatSlot::B, .pinned = true};
    const auto row = picker_row(quiet, 15);
    CHECK(row.state == L"Chat B (pinned), Waiting quietly" && row.destination == L"Waiting list");
    CHECK(tray_request(row, quiet.muted.front(), 15) == L"Claude Code  R&&D  Question #5  \u00b7  15 sec  (snoozed for 5 min)");
    CHECK(tray_counts({quiet})[0].second == L"1 waiting quietly");
    CHECK(tray_counts({quiet, {"codex", "work", Status::Running, 0}})[0].second == L"1 working, 1 waiting quietly");
}
