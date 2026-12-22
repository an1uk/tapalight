// The words of the window and the tray, one test for each thing they can say.
#include <string>

#include "app/labels.h"
#include "check.h"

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

TEST(shown_text_survives_bytes_that_are_not_utf8) {
    CHECK(!shown_text("\xFF\xFE broken").empty());
}
