// What each action does, told by a World that only records.
#include <windows.h>

#include <algorithm>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "actions/action.h"
#include "check.h"
#include "other_tools.h"
#include "recorder.h"

using namespace tl;

namespace {

struct Rig {
    Recorder world;
    Binding binding;
    Dictation dictation;
    Memory memory;
    double waited = 0;  // how long the press is said to have waited

    Call call(bool right, double now) { return {world, binding, dictation, right, now, memory, waited}; }
    void press(const char *id, double now = 0) { findAction(id, Kind::Key).press(call(false, now)); }
    void release(const char *id, double now = 0) { findAction(id, Kind::Key).release(call(false, now)); }
    Log pressed(const char *id, const char *tool = nullptr) {
        if (tool) binding.value = tool;
        press(id);
        return world.take();
    }
    Log turned(const char *id, bool right) {
        findAction(id, Kind::Turn).press(call(right, 0));
        return world.take();
    }
    void tick(double now) { memory.dictating.tick(world, now); }
};

std::string noticeOf(Rig &r) { return std::exchange(r.memory.notice, std::nullopt).value_or(""); }

}  // namespace

TEST(Action_ids_are_unique_and_every_action_is_whole) {
    std::set<std::pair<std::string_view, Kind>> seen;
    for (const Action *action : allActions()) {
        CHECK(seen.emplace(action->id, action->kind).second);
        CHECK(&findAction(action->id, action->kind) == action);
        CHECK(action->name && *action->name);
        CHECK(action->group);
        CHECK(action->warning);
        CHECK(action->press);
    }
    for (const char *id : {"own", "none", "ai-accept", "ai-attention", "ai-dictate", "ai-stop", "ai-mode", "ai-open",
                           "ai-new", "ai-choose", "ai-review", "ai-review-waiting", "ai-slot-a", "ai-slot-b", "switch-layout",
                           "lights-pause", "lights-clear", "shortcut", "copy",
                           "paste", "undo", "screenshot", "enter", "open", "media-play", "media-next",
                           "media-previous", "media-mute", "win-lock", "win-desktop", "win-dictation"})
        CHECK(seen.erase({id, Kind::Key}) == 1);
    for (const char *id : {"own", "none", "volume", "scroll", "zoom", "tabs", "undo-redo", "tracks", "sessions",
                           "shortcuts"})
        CHECK(seen.erase({id, Kind::Turn}) == 1);
    CHECK(seen.empty());
}

TEST(An_unknown_action_is_the_controls_own_function) {
    for (const Kind kind : {Kind::Key, Kind::Turn}) {
        CHECK(findAction("from-a-later-version", kind).id == "own");
        CHECK(findAction("", kind).id == "own");
        CHECK(findAction("", kind).kind == kind);
    }
    CHECK(findAction("volume", Kind::Key).id == "own");
    CHECK(findAction("ai-stop", Kind::Turn).id == "own");
}

TEST(The_actions_of_every_layout_exist) {
    for (const Layout &layout : layouts()) {
        const Keys &keys = layout.keys;
        for (const Binding *binding : {&keys.left, &keys.middle, &keys.right, &keys.press})
            CHECK(findAction(binding->action, Kind::Key).id == binding->action);
        CHECK(findAction(keys.turn.action, Kind::Turn).id == keys.turn.action);
    }
}

TEST(A_layout_asks_nothing_of_the_user) {
    for (const Layout &layout : layouts())
        for (int key = 0; key < kKeys; key++) {
            const Detail detail = actionOf(layout.keys, key).detail;
            CHECK(detail == Detail::None || detail == Detail::Dictation);  // which works as each tool has it
        }
}

TEST(Details_and_warnings) {
    CHECK(findAction("shortcut", Kind::Key).detail == Detail::Shortcut);
    CHECK(findAction("shortcuts", Kind::Turn).detail == Detail::TwoShortcuts);
    CHECK(findAction("open", Kind::Key).detail == Detail::Target);
    CHECK(findAction("ai-dictate", Kind::Key).detail == Detail::Dictation);
    CHECK(findAction("ai-open", Kind::Key).detail == Detail::Tool);
    CHECK(findAction("ai-new", Kind::Key).detail == Detail::Tool);
    for (const Action *action : allActions()) CHECK((action->offers != nullptr) == (action->detail == Detail::Tool));
    CHECK(findAction("copy", Kind::Key).detail == Detail::None);
    CHECK(findAction("enter", Kind::Key).warning == std::wstring(L"Enter can approve something you have not read."));
    CHECK(findAction("copy", Kind::Key).warning == std::wstring());
    CHECK(findAction("ai-accept", Kind::Key).warning ==
          std::wstring(L"Accept presses Enter in AI apps, terminals, VS Code and Cursor. Read what it approves."));
    CHECK(findAction("ai-accept", Kind::Key).detail == Detail::None);
}

TEST(The_common_actions_say_what_they_press) {
    CHECK(findAction("ai-accept", Kind::Key).name == std::wstring(L"Accept or send (Enter)"));
    CHECK(findAction("ai-stop", Kind::Key).name == std::wstring(L"Stop or reject (Esc)"));
    // Its key is each tool's own, so the name gives none.
    CHECK(findAction("ai-mode", Kind::Key).name == std::wstring(L"Switch mode"));
    CHECK(findAction("ai-mode", Kind::Key).caption == std::wstring(L"Mode"));
}

namespace {

// The ids of the short list of that kind, in its order.
std::vector<std::string_view> shortList(Kind kind) {
    std::vector<const Action *> common;
    for (const Action *action : allActions())
        if (action->kind == kind && action->common) common.push_back(action);
    std::ranges::sort(common, {}, &Action::common);
    std::vector<std::string_view> ids;
    for (const Action *action : common) ids.push_back(action->id);
    return ids;
}

}  // namespace

TEST(The_short_list_of_each_kind_is_what_such_keypads_do) {
    CHECK(shortList(Kind::Key) == std::vector<std::string_view>{"ai-accept", "ai-stop", "ai-dictate", "ai-attention",
                                                                    "ai-mode"});
    CHECK(shortList(Kind::Turn) == std::vector<std::string_view>{"scroll", "sessions", "volume"});
}

TEST(The_places_in_a_short_list_are_1_to_5_with_none_twice) {
    for (const Kind kind : {Kind::Key, Kind::Turn}) {
        std::vector<int> places;
        for (const Action *action : allActions())
            if (action->kind == kind && action->common) places.push_back(action->common);
        std::ranges::sort(places);
        CHECK(places.size() <= 5);
        for (size_t i = 0; i < places.size(); i++) CHECK(places[i] == static_cast<int>(i) + 1);
    }
}

TEST(A_caption_fits_a_keycap) {
    for (const Action *action : allActions()) {
        REQUIRE(action->caption);
        const std::wstring caption = action->caption;
        CHECK(caption.size() <= 14);
        // And the name of any other is short enough to stand on one itself.
        if (caption.empty()) CHECK(std::wstring(action->name).size() <= 14);
        // One that is common, or that a control has before anything is chosen, has a caption of its own.
        if (action->common || action->id == "own" || action->id == "none") CHECK(!caption.empty());
        // The choices stand two side by side, so the name of one has half the width of the page.
        if (action->common || action->id == "own") CHECK(std::wstring(action->name).size() <= 34);
    }
    CHECK(findAction("ai-accept", Kind::Key).caption == std::wstring(L"Accept"));
    CHECK(findAction("ai-attention", Kind::Key).caption == std::wstring(L"Go to session"));
    CHECK(findAction("copy", Kind::Key).caption == std::wstring());  // its name is short enough
}

TEST(Only_dictation_has_something_to_let_go) {
    for (const Action *action : allActions()) CHECK((action->release != nullptr) == (action->id == "ai-dictate"));
}

TEST(Only_Stop_may_be_done_while_another_action_is_under_way) {
    for (const Action *action : allActions()) {
        CHECK(action->atOnce == (action->id == "ai-stop"));
        if (!action->atOnce) continue;
        CHECK(!action->release && !action->keys && !action->sent);
        for (const Place &place : {at::none, at::claude, at::codex, at::terminal, at::editor}) {
            Rig r;
            r.world.inFront = place;
            action->press(r.call(false, 0));
            for (const std::string &line : r.world.take()) CHECK(line.starts_with("down ") || line.starts_with("up "));
            CHECK(!r.memory.problem && !r.memory.session && !r.memory.dictating.active());
        }
    }
}

TEST(Own_and_none_do_nothing) {
    Rig r;
    for (const char *id : {"own", "none"}) {
        CHECK(r.pressed(id).empty());
        CHECK(r.turned(id, true).empty());
    }
}

TEST(Keyboard_actions_send_their_keys) {
    Rig r;
    CHECK(r.pressed("copy") == tapped("Ctrl+C"));
    CHECK(r.pressed("paste") == tapped("Ctrl+V"));
    CHECK(r.pressed("undo") == tapped("Ctrl+Z"));
    CHECK(r.pressed("screenshot") == tapped("Win+Shift+S"));
    CHECK(r.pressed("enter") == tapped("Enter"));
    r.binding.value = "Ctrl+Alt+K";
    CHECK(r.pressed("shortcut") == tapped("Ctrl+Alt+K"));
    for (const char *bad : {"", "nonsense", "F19"}) {
        r.binding.value = bad;
        CHECK(r.pressed("shortcut").empty());
    }
}

TEST(Dial_actions_send_their_keys) {
    Rig r;
    CHECK(r.turned("scroll", false) == Log{"wheel 3"});
    CHECK(r.turned("scroll", true) == Log{"wheel -3"});
    CHECK(r.turned("zoom", false) == Log{"wheel -1 ctrl"});
    CHECK(r.turned("zoom", true) == Log{"wheel 1 ctrl"});
    CHECK(r.turned("tabs", false) == tapped("Ctrl+Shift+Tab"));
    CHECK(r.turned("tabs", true) == tapped("Ctrl+Tab"));
    CHECK(r.turned("undo-redo", false) == tapped("Ctrl+Z"));
    CHECK(r.turned("undo-redo", true) == tapped("Ctrl+Y"));
    r.binding.value = "Left";
    r.binding.value2 = "Ctrl+Right";
    CHECK(r.turned("shortcuts", false) == tapped("Left"));
    CHECK(r.turned("shortcuts", true) == tapped("Ctrl+Right"));
    r.binding.value2 = "";
    CHECK(r.turned("shortcuts", true).empty());
}

TEST(Media_actions_send_media_keys) {
    Rig r;
    const auto vk = [](int code) { return tapped("vk" + std::to_string(code)); };
    CHECK(r.pressed("media-play") == vk(VK_MEDIA_PLAY_PAUSE));
    CHECK(r.pressed("media-next") == vk(VK_MEDIA_NEXT_TRACK));
    CHECK(r.pressed("media-previous") == vk(VK_MEDIA_PREV_TRACK));
    CHECK(r.pressed("media-mute") == vk(VK_VOLUME_MUTE));
    CHECK(r.turned("volume", false) == vk(VK_VOLUME_DOWN));
    CHECK(r.turned("volume", true) == vk(VK_VOLUME_UP));
    CHECK(r.turned("tracks", false) == vk(VK_MEDIA_PREV_TRACK));
    CHECK(r.turned("tracks", true) == vk(VK_MEDIA_NEXT_TRACK));
}

TEST(Windows_and_light_actions) {
    Rig r;
    CHECK(r.pressed("win-lock") == Log{"lock"});
    CHECK(r.pressed("win-desktop") == tapped("Win+D"));
    CHECK(r.pressed("win-dictation") == tapped("Win+H"));
    CHECK(r.pressed("lights-pause") == Log{"pause"});
    CHECK(r.pressed("lights-clear") == Log{"clear"});
}

TEST(Open_opens_what_was_chosen) {
    Rig r;
    CHECK(r.pressed("open").empty());
    r.binding.value = "C:\\Caf\xC3\xA9\\notes & more.txt";
    CHECK(r.pressed("open") == Log{"open " + r.binding.value});
    r.binding.value = std::string("C:\\a.txt\0.exe", 13);
    CHECK(r.pressed("open").empty());
    r.binding.value = "https://example.com/\r\n";
    CHECK(r.pressed("open").empty());
}

TEST(Only_whole_paths_and_web_addresses_are_opened) {
    for (const char *good : {"C:\\a b\\c.txt", "d:/x", "\\\\server\\share\\x", "http://a", "HTTPS://example.com/?a=1&b=2"})
        CHECK(safeTarget(good));
    for (const char *bad : {"", "notepad", "notepad.exe", "..\\x.exe", "\\x", "C:x", "C:", "file:///C:/x", "javascript:x",
                            "ms-settings:", "shell:AppsFolder", "http:", "https://", "\\\\.\\pipe\\x",
                            "\\\\?\\C:\\x", "\\\\", "\"C:\\x\"", "https://a\n", "C:\\\xFF"})
        CHECK(!safeTarget(bad));
}

TEST(What_could_not_be_opened_is_a_problem_that_names_nothing) {
    Rig r;
    r.binding.value = "C:\\secret.txt";
    r.press("open");
    CHECK(!r.memory.problem);
    r.world.opens = false;
    r.press("open");
    REQUIRE(r.memory.problem);
    CHECK(r.memory.problem->find("secret") == std::string::npos);
    r.memory.problem.reset();
    r.binding.value = "notepad";
    CHECK(r.pressed("open") == Log{"open C:\\secret.txt", "open C:\\secret.txt"});  // the two above
    CHECK(r.memory.problem);
}

TEST(Stop_sends_Esc_to_an_AI_app_a_terminal_or_an_editor_only) {
    Rig r;
    CHECK(r.pressed("ai-stop").empty());
    CHECK(noticeOf(r) == "Stop works only while an AI app, a terminal, VS Code or Cursor is in front.");
    for (const Place &app : {at::claude, at::codex, at::terminal, at::editor}) {
        r.world.inFront = app;
        CHECK(r.pressed("ai-stop") == tapped("Esc"));
        CHECK(noticeOf(r) == "");
    }
}

TEST(Accept_sends_one_Enter_to_an_AI_app_a_terminal_or_an_editor_only) {
    Rig r;
    CHECK(r.pressed("ai-accept").empty());
    CHECK(noticeOf(r) == "Accept works only while an AI app, a terminal, VS Code or Cursor is in front.");
    for (const Place &app : {at::claude, at::codex, at::terminal, at::editor}) {
        r.world.inFront = app;
        CHECK(r.pressed("ai-accept") == tapped("Enter"));
        CHECK(noticeOf(r) == "");
    }
}

TEST(Accept_presses_nothing_while_a_modifier_is_held) {
    Rig r;
    r.world.inFront = at::claude;
    r.world.modifier = true;  // with Shift it would be a new line, with Ctrl or Alt another answer
    CHECK(r.pressed("ai-accept").empty());
    CHECK(noticeOf(r) == "Accept does nothing while Ctrl, Shift, Alt or the Windows key is held. Let go of it and "
                         "press Accept again.");
    r.world.modifier = false;
    CHECK(r.pressed("ai-accept") == tapped("Enter"));
    CHECK(noticeOf(r) == "");
    r.world.inFront = at::none;  // where it works is said first
    r.world.modifier = true;
    CHECK(r.pressed("ai-accept").empty());
    CHECK(noticeOf(r) == "Accept works only while an AI app, a terminal, VS Code or Cursor is in front.");
}

TEST(Accept_presses_nothing_for_a_press_that_waited) {
    Rig r;
    r.world.inFront = at::claude;
    const std::string late = "That press of Accept reached Tapalight more than half a second late, so it pressed "
                             "nothing. Press it again if you still mean it.";
    r.waited = 0.6;  // what it would approve may not be what was there at the press
    CHECK(r.pressed("ai-accept").empty());
    CHECK(noticeOf(r) == late);
    r.world.modifier = true;  // that is said first: letting go of a key would not make the press any newer
    CHECK(r.pressed("ai-accept").empty());
    CHECK(noticeOf(r) == late);
    r.world.modifier = false;
    r.waited = 0.5;
    CHECK(r.pressed("ai-accept") == tapped("Enter"));
    CHECK(noticeOf(r) == "");
    r.waited = 60;  // Stop is better late than never
    CHECK(r.pressed("ai-stop") == tapped("Esc"));
    CHECK(noticeOf(r) == "");
}

TEST(An_editor_is_neither_dictated_to_nor_given_another_mode) {
    Rig r;
    r.world.inFront = at::editor;
    CHECK(r.pressed("ai-mode").empty());
    CHECK(noticeOf(r) == "Switch mode has no key for what is in front. So far it works in a terminal only.");
    r.world.open.clear();
    r.press("ai-dictate");
    CHECK(!r.memory.dictating.active());
    CHECK(r.world.take() == Log{"forward claude", "forward codex"});
    CHECK(noticeOf(r) == "The app to dictate to was not found. Bring an AI app or a terminal to the front.");
}

TEST(Going_to_a_session_says_why_nothing_is_seen_to_happen) {
    const std::string none = "Tapalight has heard of no AI chat that is running, waiting for you or just finished.";
    const std::string here = "No AI chat is waiting for you, and the app or terminal to go to is already in front.";
    Rig r;
    r.pressed("ai-attention");
    CHECK(noticeOf(r) == none);
    r.turned("sessions", true);
    CHECK(noticeOf(r) == none);
    // Without the id Claude's app gives a chat there is no link to it: with the app in front nothing more can be done.
    r.world.all = {{"claude", "c", Status::Running, 1}};
    r.world.inFront = at::claude;
    CHECK(r.pressed("ai-attention") == Log{"forward claude"});
    CHECK(noticeOf(r) == here);
    r.turned("sessions", true);
    CHECK(noticeOf(r) == "The app or terminal of that chat is already in front. Tapalight cannot show the chat itself.");
    r.world.inFront = at::none;  // there is something to see
    r.pressed("ai-attention");
    CHECK(noticeOf(r) == "");
    r.turned("sessions", true);
    CHECK(noticeOf(r) == "");
    // One that waits is linked to; if that does not work, it is not said that none waits.
    r.world.inFront = at::claude;
    r.world.all = {{"claude", "c", Status::Attention, 1}};
    r.pressed("ai-attention");
    CHECK(noticeOf(r) == "");
    r.world.links = false;
    r.pressed("ai-attention");
    CHECK(noticeOf(r) == "A chat needs you. Its app, or a terminal, is already in front.");
    r.world.open.clear();
    r.pressed("ai-attention");
    CHECK(noticeOf(r) == "No window was found for that AI chat.");
    r.turned("sessions", true);
    CHECK(noticeOf(r) == "No window was found for that AI chat.");
}

TEST(Clearing_says_so_if_no_light_is_finished) {
    Rig r;
    r.world.all = {{"codex", "x", Status::Running, 1}};
    r.pressed("lights-clear");
    CHECK(noticeOf(r) == "There is no finished light to clear.");
    r.world.all.push_back({"codex", "y", Status::Failed, 1});
    CHECK(r.pressed("lights-clear") == Log{"clear"});
    CHECK(noticeOf(r) == "");
}

TEST(Opening_an_AI_app_that_is_not_there_says_so) {
    Rig r;
    r.pressed("ai-open", "claude");
    CHECK(noticeOf(r) == "");
    r.world.open.clear();
    r.world.starts = false;
    r.pressed("ai-open", "claude");
    CHECK(noticeOf(r) == "Claude could not be opened.");
    r.world.links = false;
    r.pressed("ai-new", "codex");
    CHECK(noticeOf(r) == "Codex could not be opened.");
}

TEST(Opening_an_app_starts_it_only_if_it_is_not_there) {
    Rig r;
    CHECK(r.pressed("ai-open", "claude") == Log{"forward claude"});
    CHECK(r.pressed("ai-open", "codex") == Log{"forward codex"});
    r.world.open.clear();
    CHECK(r.pressed("ai-open", "claude") == Log{"forward claude", "start claude"});
    CHECK(r.pressed("ai-open", "codex") == Log{"forward codex", "start codex"});
}

TEST(New_sessions) {
    Rig r;
    CHECK(r.pressed("ai-new", "claude") == Log{"link claude://code/new"});
    CHECK(r.pressed("ai-new", "codex") == Log{"link codex://threads/new"});
    r.world.links = false;
    CHECK(r.pressed("ai-new", "claude") == Log{"link claude://code/new", "forward claude"});
    CHECK(r.pressed("ai-new", "codex") == Log{"link codex://threads/new", "forward codex"});
}

TEST(An_action_for_a_tool_that_is_not_known_does_nothing) {
    Rig r;
    r.world.open.clear();
    for (const char *id : {"ai-open", "ai-new"})
        for (const char *tool : {"", "from-a-later-version"}) {
            CHECK(r.pressed(id, tool).empty());
            CHECK(!r.memory.problem);
        }
}

TEST(Session_ids_that_may_go_into_a_link) {
    CHECK(safeSessionId("019a-B_c"));
    CHECK(safeSessionId(std::string(128, 'a')));
    CHECK(!safeSessionId(std::string(129, 'a')));
    for (const char *id : {"", "a b", "a&b", "a/b", "a\"b", "a'b", "a?b", "a#b", "a%41", "..", "a\nb", "\xC3\xA9"})
        CHECK(!safeSessionId(id));
    CHECK(!safeSessionId(std::string_view("a\0", 2)));
}

TEST(Attention_goes_to_the_most_pressing_session) {
    Rig r;
    CHECK(r.pressed("ai-attention").empty());
    // The order of sessions(): the most urgent first, "failed" before "done".
    r.world.all = {{"codex", "asks", Status::Attention, 1}, {"codex", "asked-before", Status::Attention, 0},
                   {"codex", "failed", Status::Failed, 9},  {"codex", "done", Status::Done, 8},
                   {"codex", "runs", Status::Running, 7}};
    CHECK(r.pressed("ai-attention") == Log{"link codex://threads/asks"});
    r.world.all.erase(r.world.all.begin(), r.world.all.begin() + 2);
    CHECK(r.pressed("ai-attention") == Log{"link codex://threads/done"});
    r.world.all.erase(r.world.all.begin() + 1);
    CHECK(r.pressed("ai-attention") == Log{"link codex://threads/failed"});
    r.world.all.erase(r.world.all.begin());
    CHECK(r.pressed("ai-attention") == Log{"link codex://threads/runs"});
}

TEST(Attention_brings_the_app_forward_when_there_is_no_link) {
    Rig r;
    r.world.all = {{"claude", "c", Status::Attention, 1}};
    CHECK(r.pressed("ai-attention") == Log{"link claude://code/needs-input"});
    r.world.links = false;
    CHECK(r.pressed("ai-attention") == Log{"link claude://code/needs-input", "forward claude"});
    r.world.open = {"terminal"};
    CHECK(r.pressed("ai-attention") == Log{"link claude://code/needs-input", "forward claude", "forward terminal"});
    r.world.links = true;
    r.world.all = {{"claude", "c", Status::Done, 1}};
    CHECK(r.pressed("ai-attention") == Log{"forward claude", "forward terminal"});
    r.world.all = {{"codex", "x", Status::Done, 1}};
    r.world.links = false;
    CHECK(r.pressed("ai-attention") == Log{"link codex://threads/x", "forward codex", "forward terminal"});
    r.world.all = {{"another", "x", Status::Done, 1}};
    CHECK(r.pressed("ai-attention") == Log{"forward terminal"});
}

namespace {

SessionInfo hosted(const char *host, Status status, const char *tool = "claude", const char *id = "c") {
    return {.tool = tool, .session = id, .status = status, .seen = 1, .host = host};
}

}  // namespace

TEST(A_chat_with_a_host_id_is_opened_by_it) {
    Rig r;
    for (const Status status : {Status::Running, Status::Done, Status::Failed, Status::Attention}) {
        r.world.all = {hosted("local_1-a", status)};
        CHECK(r.pressed("ai-attention") == Log{"link claude://code/continue?session=local_1-a"});
        CHECK(r.turned("sessions", true) == Log{"link claude://code/continue?session=local_1-a"});
        CHECK(noticeOf(r) == "");
    }
    // The app comes forward if the link does not open.
    r.world.links = false;
    CHECK(r.pressed("ai-attention") == Log{"link claude://code/continue?session=local_1-a", "forward claude"});
}

TEST(Without_a_host_id_that_may_go_into_a_link_a_chat_goes_where_it_did) {
    Rig r;
    for (const char *host : {"", "local_a&b", "local_a b", "local_a/../b"}) {
        r.world.all = {hosted(host, Status::Attention)};
        CHECK(r.pressed("ai-attention") == Log{"link claude://code/needs-input"});
        r.world.all = {hosted(host, Status::Running)};
        CHECK(r.pressed("ai-attention") == Log{"forward claude"});
    }
    // A tool without such a link goes by its own id, whatever it is said to be called.
    r.world.all = {hosted("local_1", Status::Running, "codex", "x")};
    CHECK(r.pressed("ai-attention") == Log{"link codex://threads/x"});
}

TEST(Going_to_a_chosen_session_says_only_what_is_true_of_it) {
    Rig r;
    r.world.inFront = at::claude;
    const SessionInfo finished = hosted("", Status::Done);
    r.world.all = {hosted("", Status::Attention, "claude", "waits"), finished};
    goTo(r.call(false, 0), finished);
    CHECK(r.world.take() == Log{"forward claude"});
    CHECK(noticeOf(r) == "The app or terminal of that chat is already in front. Tapalight cannot show the chat itself.");
    r.world.open.clear();
    goTo(r.call(false, 0), finished);
    CHECK(noticeOf(r) == "No window was found for that AI chat.");
}

TEST(Choosing_a_session_opens_the_list_and_nothing_else) {
    Rig r;
    CHECK(r.pressed("ai-choose").empty());
    CHECK(noticeOf(r) == "Tapalight has heard of no AI chat that is running, waiting for you or just finished.");
    CHECK(!r.memory.picker.isOpen());
    r.world.all = {hosted("local_1", Status::Attention)};
    CHECK(r.pressed("ai-choose").empty());  // whoever runs the action shows it
    CHECK(noticeOf(r) == "");
    CHECK(r.memory.picker.isOpen());
    CHECK(findAction("ai-choose", Kind::Key).common == 0);
}

TEST(Review_only_skips_the_list_for_one_chat_with_a_safe_specific_link) {
    Rig r;
    CHECK(r.pressed("ai-review").empty());
    CHECK(!noticeOf(r).empty());
    CHECK(!r.memory.picker.isOpen());
    r.world.all = {hosted("local_1", Status::Attention)};
    CHECK(r.pressed("ai-review") == Log{"link claude://code/continue?session=local_1"});
    CHECK(!r.memory.picker.isOpen());
    r.world.all = {hosted("", Status::Done, "codex", "abc_2")};
    CHECK(r.pressed("ai-review") == Log{"link codex://threads/abc_2"});
    CHECK(!r.memory.picker.isOpen());
    r.world.all.push_back(hosted("local_1", Status::Attention));
    CHECK(r.pressed("ai-review").empty());
    CHECK(r.memory.picker.view(0).rows.size() == 2);
    CHECK(r.memory.picker.close()->tool == "claude");
    for (const auto &only : {hosted("", Status::Attention), hosted("bad&id", Status::Running),
                             hosted("", Status::Running, "codex", "bad/id"), hosted("", Status::Done, "unknown")}) {
        r.world.all = {only};
        CHECK(r.pressed("ai-review").empty());
        CHECK(r.memory.picker.isOpen());
        r.memory.picker.close();
    }
}

TEST(Review_does_not_silently_fall_back_to_a_different_window_when_the_link_fails) {
    Rig r;
    r.world.all = {hosted("local_1", Status::Attention)};
    r.world.links = false;
    CHECK(r.pressed("ai-review") == Log{"link claude://code/continue?session=local_1"});
    CHECK(r.memory.picker.isOpen());
    CHECK(r.memory.picker.view(0).failedLink == "claude://code/continue?session=local_1");
    CHECK(!noticeOf(r).empty());
    goTo(r.call(false, 1), *r.memory.picker.close());
    CHECK(r.world.take() == Log{"link claude://code/continue?session=local_1", "forward claude"});
    CHECK(noticeOf(r).find("Check which chat") != std::string::npos);
    r.press("ai-choose");
    CHECK(r.memory.picker.view(2).failedLink.empty());
}

TEST(Review_waiting_only_jumps_to_a_single_exact_wait_and_otherwise_shows_the_destinations) {
    Rig r;
    const auto work = hosted("", Status::Running, "codex", "work");
    r.world.all = {work};
    CHECK(r.pressed("ai-review-waiting").empty());
    REQUIRE(r.memory.picker.isOpen());
    CHECK(r.memory.picker.close()->session == "work");
    r.world.all.push_back(hosted("local_1", Status::Attention));
    CHECK(r.pressed("ai-review-waiting") == Log{"link claude://code/continue?session=local_1"});
    CHECK(!r.memory.picker.isOpen());
    r.world.links = false;
    CHECK(r.pressed("ai-review-waiting") == Log{"link claude://code/continue?session=local_1"});
    CHECK(r.memory.picker.view(0).failedLink == "claude://code/continue?session=local_1");
    REQUIRE(r.memory.picker.view(0).rows.size() == 1);
    CHECK(r.memory.picker.close()->tool == "claude");
    r.world.all.back().host = "bad&id";
    CHECK(r.pressed("ai-review-waiting").empty());
    REQUIRE(r.memory.picker.view(0).rows.size() == 1);
    CHECK(sessionLink(*r.memory.picker.close()).destination == Destination::WaitingList);
}

TEST(Waiting_review_stays_filtered_and_closes_when_the_selected_chat_stops_waiting) {
    Rig r;
    r.world.all = {hosted("", Status::Running, "codex", "work"), hosted("local", Status::Attention),
                   hosted("", Status::Attention, "codex", "two")};
    CHECK(r.pressed("ai-review-waiting").empty());
    REQUIRE(r.memory.picker.view(0).rows.size() == 2);
    r.memory.picker.turn(true, 1);
    r.world.all[1].status = Status::Done;
    r.world.all[0].status = Status::Attention;
    r.memory.picker.refresh(r.world.all);
    auto view = r.memory.picker.view(2);
    REQUIRE(view.rows.size() == 2);
    CHECK(view.chosen == 0 && view.rows[0].session == "two" && view.rows[1].session == "work");
    r.world.all[2].status = Status::Running;
    r.memory.picker.refresh(r.world.all);
    CHECK(!r.memory.picker.isOpen());
    r.pressed("ai-choose");
    CHECK(r.memory.picker.view(3).rows.size() == 3);
}

TEST(Slot_shortcuts_use_the_assigned_chat_even_when_another_needs_attention) {
    Rig r;
    r.world.all = {hosted("local", Status::Attention), hosted("", Status::Running, "codex", "two")};
    CHECK(r.pressed("ai-slot-a").empty() && !noticeOf(r).empty());
    r.world.all[0].slot = ChatSlot::B;
    r.world.all[1].slot = ChatSlot::A;
    CHECK(r.pressed("ai-slot-a") == Log{"link codex://threads/two"});
    CHECK(r.pressed("ai-slot-b") == Log{"link claude://code/continue?session=local"});
}

TEST(Accept_is_guarded_after_every_way_of_switching_AI_chats) {
    for (const char *action : {"ai-attention", "ai-review", "ai-review-waiting", "ai-slot-a", "ai-slot-b",
                               "sessions", "ai-new", "ai-open", "ai-dictate"}) {
        Rig r;
        r.world.all = {hosted("local_1", Status::Attention)};
        r.world.all[0].slot = std::string_view(action) == "ai-slot-a" ? ChatSlot::A : ChatSlot::B;
        r.binding.value = "claude";
        if (std::string_view(action) == "sessions") r.turned(action, true);
        else r.pressed(action);
        r.world.inFront = at::claude;
        r.press("ai-accept", 0.9);
        CHECK(r.world.take().empty());
        CHECK(noticeOf(r).find("Check the chat") != std::string::npos);
        r.press("ai-accept", 1.0);
        CHECK(r.world.take() == tapped("Enter"));
    }
}

TEST(An_unsafe_session_id_never_reaches_a_link) {
    Rig r;
    for (const char *id : {"a&b", "a/../b", "a\"b", "a b", "a?prompt=x"}) {
        r.world.all = {{"codex", id, Status::Attention, 1}};
        CHECK(r.pressed("ai-attention") == Log{"forward codex"});
        CHECK(r.turned("sessions", true) == Log{"forward codex"});
    }
}

TEST(The_dial_steps_through_the_sessions) {
    Rig r;
    CHECK(r.turned("sessions", true).empty());
    r.world.all = {{"codex", "b", Status::Attention, 9}, {"claude", "z", Status::Done, 8},
                   {"codex", "a", Status::Done, 7}};
    CHECK(r.turned("sessions", true) == Log{"forward claude"});
    CHECK(r.turned("sessions", true) == Log{"link codex://threads/a"});
    std::swap(r.world.all[0], r.world.all[2]);  // urgency changes nothing
    CHECK(r.turned("sessions", true) == Log{"link codex://threads/b"});
    CHECK(r.turned("sessions", true) == Log{"forward claude"});
    CHECK(r.turned("sessions", false) == Log{"link codex://threads/b"});
    CHECK(r.turned("sessions", false) == Log{"link codex://threads/a"});
    // The one it is on ends: the next is still the next.
    std::erase_if(r.world.all, [](const SessionInfo &s) { return s.session == "a"; });
    CHECK(r.turned("sessions", true) == Log{"link codex://threads/b"});
    r.world.all = {{"claude", "z", Status::Attention, 8}};
    CHECK(r.turned("sessions", true) == Log{"link claude://code/needs-input"});

    Rig back;
    back.world.all = {{"codex", "a", Status::Done, 9}, {"codex", "b", Status::Done, 8}};
    CHECK(back.turned("sessions", false) == Log{"link codex://threads/b"});
}

// Dictation.

TEST(Dictation_holds_the_key_in_Claude_and_in_a_terminal) {
    const ClaudeHearsPrograms with;
    for (const auto &[app, keys] : {std::pair{at::claude, "RightCtrl"}, std::pair{at::terminal, "Space"}}) {
        Rig r;
        r.world.inFront = app;
        r.press("ai-dictate");
        CHECK(r.memory.dictating.active());
        CHECK(r.world.take() == Log{std::string("down ") + keys});
        r.world.inFront = at::none;  // it is still held, but nothing more is typed there
        r.tick(100);
        CHECK(r.world.take().empty());
        r.release("ai-dictate", 101);
        CHECK(!r.memory.dictating.active());
        CHECK(r.world.take() == Log{std::string("up ") + keys});
        r.release("ai-dictate", 102);
        CHECK(r.world.take().empty());
    }
}

// Claude Code knows a held key only by its repeats, which Windows does not make for a key sent by a program.
TEST(Dictation_repeats_the_key_in_a_terminal_as_a_keyboard_does) {
    const ClaudeHearsPrograms with;
    Rig r;
    r.world.inFront = at::terminal;
    r.press("ai-dictate", 10);
    CHECK(r.world.take() == Log{"down Space"});
    r.tick(10.01);
    CHECK(r.world.take().empty());
    r.tick(10.04);
    CHECK(r.world.take() == Log{"down Space"});
    r.tick(10.05);
    CHECK(r.world.take().empty());
    r.world.inFront = at::claude;
    r.tick(11);
    CHECK(r.world.take().empty());
    r.world.inFront = at::terminal;
    r.tick(12);
    CHECK(r.world.take() == Log{"down Space"});
    r.release("ai-dictate", 13);
    CHECK(r.world.take() == Log{"up Space"});

    r.world.inFront = at::claude;
    r.press("ai-dictate", 20);
    r.tick(21);
    CHECK(r.world.take() == Log{"down RightCtrl"});
}

TEST(Dictation_taps_twice_in_Codex) {
    Rig r;
    r.world.inFront = at::codex;
    r.press("ai-dictate");
    CHECK(r.world.take() == tapped("Ctrl+Shift+D"));
    r.release("ai-dictate", 3);
    CHECK(r.world.take() == tapped("Ctrl+Shift+D"));
    CHECK(!r.memory.dictating.active());
}

TEST(The_release_goes_the_way_the_press_went) {
    const ClaudeHearsPrograms with;
    Rig r;
    r.world.inFront = at::claude;
    r.press("ai-dictate");
    r.world.take();
    r.world.inFront = at::codex;
    r.dictation.apps["claude"] = "Space";  // changed meanwhile
    r.release("ai-dictate", 1);
    CHECK(r.world.take() == Log{"up RightCtrl"});

    r.press("ai-dictate", 2);
    CHECK(r.world.take() == tapped("Ctrl+Shift+D"));
    r.world.inFront = at::claude;
    r.release("ai-dictate", 3);
    CHECK(r.world.take().empty());  // the tap would land in another app
    CHECK(!r.memory.dictating.active());
    r.tick(4);
    CHECK(r.world.take().empty());
    r.world.inFront = at::codex;  // it still listens
    r.tick(5);
    CHECK(r.world.take() == tapped("Ctrl+Shift+D"));
    CHECK(!r.memory.dictating.owes());
    r.tick(6);
    CHECK(r.world.take().empty());
}

TEST(Codex_still_listening_is_told_to_stop_once_and_only_when_safe) {
    const ClaudeHearsPrograms with;
    Rig r;
    const auto leave = [&](double now) {
        r.world.inFront = at::codex;
        r.press("ai-dictate", now);
        r.world.inFront = at::none;
        r.release("ai-dictate", now + 1);
        CHECK(r.world.take() == tapped("Ctrl+Shift+D"));
        CHECK(r.memory.dictating.owes());
    };
    leave(1);
    r.world.inFront = at::codex;
    r.press("ai-dictate", 3);
    CHECK(r.world.take().empty());  // it is listening already: it only has to go on
    CHECK(r.memory.dictating.active());
    r.release("ai-dictate", 4);
    CHECK(r.world.take() == tapped("Ctrl+Shift+D"));
    CHECK(!r.memory.dictating.owes());

    leave(5);  // the same on the way back to it
    r.dictation.where = "codex";
    r.press("ai-dictate", 7);
    r.world.take();
    r.world.inFront = at::codex;
    r.tick(7.1);
    CHECK(r.world.take().empty());
    r.release("ai-dictate", 8);
    CHECK(r.world.take() == tapped("Ctrl+Shift+D"));

    leave(10);
    r.world.inFront = at::claude;  // not while a key is held there
    r.press("ai-dictate", 12);
    r.world.inFront = at::codex;
    r.tick(13);
    CHECK(r.world.take() == Log{"down RightCtrl"});
    r.release("ai-dictate", 14);
    r.tick(14.1);
    CHECK(r.world.take() == Log{"up RightCtrl", "down Ctrl+Shift+D", "up Ctrl+Shift+D"});

    leave(20);  // the tap would become another shortcut
    r.world.inFront = at::codex;
    r.world.modifier = true;
    r.tick(22);
    CHECK(r.world.take().empty());
    CHECK(r.memory.dictating.owes());
    r.world.modifier = false;
    r.tick(23);
    CHECK(r.world.take() == tapped("Ctrl+Shift+D"));

    leave(30);  // Codex was started again: the tap would make it listen
    r.world.inFront = at::codex;
    r.world.process = 2;
    r.tick(32);
    CHECK(r.world.take().empty());
    CHECK(!r.memory.dictating.owes());

    leave(40);  // a minute after letting go it may have stopped by itself
    r.tick(42);
    r.world.inFront = at::codex;
    r.tick(103);
    CHECK(r.world.take().empty());
    CHECK(!r.memory.dictating.owes());
}

TEST(A_release_that_Windows_did_not_take_is_tried_again) {
    const ClaudeHearsPrograms with;
    Rig r;
    r.world.inFront = at::claude;
    r.press("ai-dictate", 1);
    r.world.take();
    r.world.delivers = false;  // the lock screen, or a program running as administrator
    r.release("ai-dictate", 2);
    CHECK(!r.memory.dictating.active());
    CHECK(r.memory.dictating.owes());
    r.tick(3);
    CHECK(r.world.take() == Log{"up RightCtrl", "up RightCtrl"});
    r.press("ai-dictate", 4);  // nothing begins on top of it
    CHECK(!r.memory.dictating.active());
    CHECK(r.world.take() == Log{"up RightCtrl"});
    r.world.delivers = true;
    r.tick(5);
    CHECK(r.world.take() == Log{"up RightCtrl"});
    CHECK(!r.memory.dictating.owes());
    r.tick(6);
    CHECK(r.world.take().empty());
}

TEST(The_time_it_takes_to_open_the_app_is_not_part_of_the_wait) {
    const ClaudeHearsPrograms with;
    Rig r;
    r.dictation.where = "claude";
    r.press("ai-dictate", 10);
    r.world.take();
    r.world.inFront = at::claude;
    r.tick(15);  // the first look, as opening it held up everything
    CHECK(r.world.take() == Log{"down RightCtrl"});
}

TEST(Dictation_goes_to_the_chosen_app_first) {
    const ClaudeHearsPrograms with;
    Rig r;
    r.dictation.where = "claude";
    r.press("ai-dictate", 10);
    CHECK(r.world.take() == Log{"forward claude"});
    CHECK(r.memory.dictating.active());
    r.tick(11);
    r.world.inFront = at::terminal;  // not the one awaited
    r.tick(11.5);
    CHECK(r.world.take().empty());
    r.world.inFront = at::claude;
    r.tick(12);
    CHECK(r.world.take() == Log{"down RightCtrl"});
    r.release("ai-dictate", 13);
    CHECK(r.world.take() == Log{"up RightCtrl"});

    r.world.inFront = at::none;
    r.dictation.where = "codex";
    r.press("ai-dictate", 20);
    r.world.inFront = at::codex;
    r.tick(20.1);
    CHECK(r.world.take() == Log{"forward codex", "down Ctrl+Shift+D", "up Ctrl+Shift+D"});
}

TEST(Dictation_does_not_begin_once_the_key_is_let_go) {
    const ClaudeHearsPrograms with;
    Rig r;
    r.dictation.where = "claude";
    r.press("ai-dictate", 10);
    r.release("ai-dictate", 10.5);
    r.world.take();
    CHECK(!r.memory.dictating.active());
    r.world.inFront = at::claude;
    r.tick(11);
    CHECK(r.world.take().empty());
}

TEST(Dictation_waits_two_seconds_for_the_app) {
    const ClaudeHearsPrograms with;
    Rig r;
    r.dictation.where = "claude";
    r.press("ai-dictate", 10);
    r.world.take();
    r.tick(10.01);
    r.world.inFront = at::claude;
    r.tick(12.1);
    CHECK(r.world.take().empty());
    CHECK(!r.memory.dictating.active());
    r.release("ai-dictate", 13);
    CHECK(r.world.take().empty());

    r.world.inFront = at::none;
    r.world.open.clear();
    r.press("ai-dictate", 20);  // nothing to go to
    CHECK(r.world.take() == Log{"forward claude"});
    CHECK(!r.memory.dictating.active());
}

TEST(Dictation_goes_to_the_session_that_needs_the_user) {
    Rig r;
    r.world.all = {{"codex", "x", Status::Attention, 1}, {"claude", "c", Status::Running, 9}};
    r.press("ai-dictate", 10);
    r.world.inFront = at::codex;
    r.tick(10.1);
    CHECK(r.world.take() == Log{"link codex://threads/x", "down Ctrl+Shift+D", "up Ctrl+Shift+D"});
    r.release("ai-dictate", 11);
    r.world.take();

    // Its app is not there: the terminal it must be in is awaited instead.
    r.world.inFront = at::none;
    r.world.open = {"terminal"};
    r.world.all = {{"claude", "c", Status::Done, 9}};
    r.press("ai-dictate", 20);
    r.world.inFront = at::terminal;
    r.tick(20.1);
    CHECK(r.world.take() == Log{"forward claude", "forward terminal", "down Space"});
}

TEST(Dictation_goes_to_the_app_used_last) {
    const ClaudeHearsPrograms with;
    Rig r;
    r.dictation.where = "last";
    r.world.all = {{"claude", "c", Status::Attention, 1}, {"codex", "x", Status::Running, 9}};
    r.press("ai-dictate", 10);
    CHECK(r.world.take() == Log{"forward codex"});
    r.release("ai-dictate", 10.1);

    // No session to tell by: the app dictated to before, or else whichever there is.
    for (const char *where : {"last", "attention"}) {
        Rig none;
        none.dictation.where = where;
        none.press("ai-dictate", 1);
        CHECK(none.world.take() == Log{"forward claude"});
        none.release("ai-dictate", 1.1);
        none.world.open = {"codex"};
        none.press("ai-dictate", 2);
        CHECK(none.world.take() == Log{"forward claude", "forward codex"});
        none.release("ai-dictate", 2.1);
        none.world.inFront = at::codex;
        none.press("ai-dictate", 3);
        none.release("ai-dictate", 4);
        none.world.take();
        none.world.inFront = at::none;
        none.press("ai-dictate", 5);
        CHECK(none.world.take() == Log{"forward codex"});
    }
}

TEST(Dictation_ends_by_itself_after_five_minutes) {
    const ClaudeHearsPrograms with;
    Rig r;
    r.world.inFront = at::claude;
    r.press("ai-dictate", 10);
    r.tick(309.9);
    CHECK(r.world.take() == Log{"down RightCtrl"});
    r.tick(310);
    CHECK(r.world.take() == Log{"up RightCtrl"});
    CHECK(!r.memory.dictating.active());
    r.tick(311);
    r.release("ai-dictate", 312);
    CHECK(r.world.take().empty());

    r.world.inFront = at::codex;
    r.press("ai-dictate", 400);
    r.world.take();
    r.tick(700);
    CHECK(r.world.take() == tapped("Ctrl+Shift+D"));
}

TEST(A_second_press_lets_go_of_the_first) {
    const ClaudeHearsPrograms with;
    Rig r;
    r.world.inFront = at::claude;
    r.press("ai-dictate", 1);
    r.press("ai-dictate", 2);
    CHECK(r.world.take() == Log{"down RightCtrl", "up RightCtrl", "down RightCtrl"});
}

TEST(Dictation_never_sends_Enter_or_a_shortcut_it_cannot_read) {
    for (const char *bad : {"Enter", "Ctrl+Enter", "", "nonsense"}) {
        for (const Place &app : {at::claude, at::codex, at::terminal}) {
            Rig r;
            r.dictation.apps = {{"claude", bad}, {"codex", bad}};
            r.dictation.terminals = {{"claude", bad}};
            r.world.inFront = app;
            r.press("ai-dictate", 1);
            CHECK(!r.memory.dictating.active());
            r.release("ai-dictate", 2);
            CHECK(r.world.take().empty());
        }
    }
}

// What the keypad itself is to send.

namespace {

constexpr HookTool kBare{"bare", {}, {}}, kPlain{"plain", {}, {}}, kFirst{"first", {}, {}}, kSecond{"second", {}, {}};
constexpr std::wstring_view kPlainPrograms[] = {L"plain.exe"}, kShared[] = {L"shared.exe"}, kOwn[] = {L"own.exe"},
                            kOwnAndShared[] = {L"own.exe", L"shared.exe"};

}  // namespace

namespace {

constexpr KeypadKey kRightCtrl{kKeyboardMode, 0x10}, kSpace{kKeyboardMode, 0, 0x2C};

Scene scene(const Place &front, std::vector<SessionInfo> sessions = {}, bool french = false) {
    const auto layout = [](bool other) { return [other](uint16_t key) { return simulatedScanCode(other, key); }; };
    return {front, std::move(sessions), {layout(french), layout(!french)}};
}

// What the middle key is to be lent for dictation.
KeyWish dictation(const Scene &where, const Dictation &settings = {}) {
    Keys keys;
    keys.middle.action = "ai-dictate";
    keys.dictation = settings;
    return wishesFor(keys, where)[static_cast<int>(Control::Middle)];
}

bool offers(const KeyWish &wish, const KeypadKey &key) { return std::ranges::find(wish.keys, key) != wish.keys.end(); }

constexpr KeypadKey kNeutral = {kKeyboardMode, 0, 0x6F};  // F20, the middle key's

}  // namespace

TEST(What_each_control_asks_of_the_keypad) {
    for (const KeyWish &wish : wishesFor({}, scene(at::none))) CHECK(wish.keys.empty());
    Keys keys = findLayout("sessions")->keys;
    keys.left.action = "from-a-later-version";
    keys.middle.action = "none";
    keys.right.action = "volume";  // the dial's
    keys.press.action = "own";
    const auto media = [](uint8_t code) { return KeypadKey{kMediaMode, code}; };
    const KeyWishes wishes = wishesFor(keys, scene(at::none));
    const auto at = [&](Control c) { return wishes[static_cast<int>(c)]; };
    CHECK(at(Control::Left).keys.empty());
    CHECK(at(Control::Middle).keys == std::vector{kNeutral});  // or it would do what it does by itself
    CHECK(at(Control::Right).keys.empty());
    CHECK(at(Control::Press).keys.empty());
    CHECK(at(Control::TurnLeft).keys == std::vector{media(11)} && at(Control::TurnLeft).now == media(11));
    CHECK(at(Control::TurnRight).keys == std::vector{media(10)} && at(Control::TurnRight).now == media(10));
}

TEST(The_keypad_is_never_lent_Enter_to_accept_as_a_held_key_repeats) {
    const Action &accept = findAction("ai-accept", Kind::Key);
    CHECK(!accept.keys && !accept.sent && !accept.release);
    Keys keys;
    keys.left.action = "ai-accept";
    const int left = static_cast<int>(Control::Left);
    for (const Place &front : {at::none, at::claude, at::codex, at::terminal}) {
        const KeyWish wish = wishesFor(keys, scene(front))[left];
        CHECK(wish.keys == std::vector{neutralKey(left)} && wish.now == neutralKey(left));
    }
}

namespace {

// What the left key, or the dial turned that way, is to send with that action. Nothing: Tapalight does it.
std::optional<KeypadKey> sentFor(const char *id, Kind kind = Kind::Key, bool right = false, bool french = false,
                                 const char *value = "", const char *value2 = "") {
    Keys keys;
    (kind == Kind::Key ? keys.left : keys.turn) = {id, value, value2};
    const Control control = kind == Kind::Key ? Control::Left : right ? Control::TurnRight : Control::TurnLeft;
    const int key = static_cast<int>(control);
    const KeyWish wish = wishesFor(keys, scene(at::none, {}, french))[key];
    REQUIRE(offers(wish, wish.now));
    CHECK(!wish.realOnly);
    for (const Place &front : {at::claude, at::codex, at::terminal})
        CHECK(wishesFor(keys, scene(front, {}, french))[key] == wish);  // whatever is in front
    if (wish.now == neutralKey(key)) return std::nullopt;
    return wish.now;
}

}  // namespace

TEST(The_keypad_sends_every_action_that_is_a_plain_key) {
    const auto media = [](uint8_t code) { return KeypadKey{kMediaMode, code}; };
    const auto key = [](uint8_t modifiers, uint8_t code) { return KeypadKey{kKeyboardMode, modifiers, code}; };
    std::set<std::pair<std::string_view, Kind>> sent;
    const auto is = [&](const char *id, const KeypadKey &wanted) {
        sent.emplace(id, Kind::Key);
        return sentFor(id) == wanted;
    };
    const auto turns = [&](const char *id, const KeypadKey &left, const KeypadKey &right) {
        sent.emplace(id, Kind::Turn);
        return sentFor(id, Kind::Turn, false) == left && sentFor(id, Kind::Turn, true) == right;
    };
    CHECK(is("media-play", media(12)));
    CHECK(is("media-next", media(15)));
    CHECK(is("media-previous", media(14)));
    CHECK(is("media-mute", media(8)));
    CHECK(turns("volume", media(11), media(10)));
    CHECK(turns("tracks", media(14), media(15)));
    CHECK(is("copy", key(1, 0x06)));
    CHECK(is("paste", key(1, 0x19)));
    CHECK(is("undo", key(1, 0x1D)));
    CHECK(is("screenshot", key(0x0A, 0x16)));
    CHECK(is("enter", key(0, 0x28)));
    CHECK(is("win-desktop", key(8, 0x07)));
    CHECK(is("win-dictation", key(8, 0x0B)));
    CHECK(turns("tabs", key(3, 0x2B), key(1, 0x2B)));
    CHECK(turns("undo-redo", key(1, 0x1D), key(1, 0x1C)));
    CHECK(sentFor("shortcut", Kind::Key, false, false, "Ctrl+Alt+K") == key(5, 0x0E));
    CHECK(sentFor("shortcuts", Kind::Turn, false, false, "Left", "Ctrl+Right") == key(0, 0x50));
    CHECK(sentFor("shortcuts", Kind::Turn, true, false, "Left", "Ctrl+Right") == key(1, 0x4F));
    sent.insert({{"shortcut", Kind::Key}, {"shortcuts", Kind::Turn}});
    for (const Action *action : allActions())  // Tapalight does the others, some dictation apart
        if (action->id != "own" && action->id != "ai-dictate" && !sent.contains({action->id, action->kind}))
            CHECK(!sentFor(std::string(action->id).c_str(), action->kind));
}

TEST(A_letter_of_an_action_is_where_the_layout_in_use_has_it) {
    const auto ctrl = [](uint8_t code) { return KeypadKey{kKeyboardMode, 1, code}; };
    CHECK(sentFor("undo", Kind::Key, false, true) == ctrl(0x1A));
    CHECK(sentFor("shortcut", Kind::Key, false, true, "Ctrl+A") == ctrl(0x14));
    CHECK(sentFor("copy", Kind::Key, false, true) == ctrl(0x06));
    Keys keys;
    keys.left.action = "undo";
    const int left = static_cast<int>(Control::Left);
    const KeyWish english = wishesFor(keys, scene(at::none))[left];
    CHECK(english.keys == std::vector{ctrl(0x1D), ctrl(0x1A)});  // both known as ours beforehand
    CHECK(wishesFor(keys, scene(at::none, {}, true))[left].now == ctrl(0x1A));
}

TEST(A_shortcut_the_keypad_cannot_send_is_left_to_Tapalight) {
    for (const char *text : {"Ctrl+A+B", "Space+Tab", "F13", "Ctrl+F18", "", "nonsense"})
        CHECK(!sentFor("shortcut", Kind::Key, false, false, text));
    CHECK(!sentFor("shortcuts", Kind::Turn, true, false, "Left", "A+B"));
    CHECK(sentFor("shortcuts", Kind::Turn, false, false, "Left", "A+B"));
    // Where one layout has the key and another does not, it goes by the one in use.
    Keys keys;
    keys.left = {"shortcut", "Ctrl+A", ""};
    const auto layout = [](uint16_t key) { return simulatedScanCode(false, key); };
    const auto without = [](uint16_t) { return uint16_t{0}; };
    const int left = static_cast<int>(Control::Left);
    const KeyWish has = wishesFor(keys, {{}, {}, {layout, without}})[left];
    const KeyWish hasNot = wishesFor(keys, {{}, {}, {without, layout}})[left];
    CHECK(has.now == KeypadKey{kKeyboardMode, 1, 0x04} && hasNot.now == neutralKey(left));
    CHECK(offers(has, neutralKey(left)) && offers(hasNot, has.now));
}

TEST(The_keypad_sends_the_key_where_one_is_held_to_dictate) {
    CHECK(kNeutral == neutralKey(static_cast<int>(Control::Middle)));
    CHECK(dictation(scene(at::claude)).now == kRightCtrl && dictation(scene(at::claude)).realOnly);
    CHECK(dictation(scene(at::terminal)).now == kSpace && !dictation(scene(at::terminal)).realOnly);
    for (const Place &other : {at::none, at::codex}) {  // Codex needs a tap at each end
        CHECK(dictation(scene(other)).now == kNeutral);
        CHECK(!dictation(scene(other)).realOnly);
    }
}

TEST(What_dictation_may_be_lent_does_not_depend_on_the_app_or_the_layout) {
    const Dictation settings{{{"claude", "Ctrl+A"}}, {}, "attention"};
    const KeyWish wish = dictation(scene(at::none), settings);
    CHECK(wish.keys.size() == 4);
    const KeypadKey english{kKeyboardMode, 1, 0x04}, french{kKeyboardMode, 1, 0x14};
    for (const KeypadKey &key : {kNeutral, kSpace, english, french}) CHECK(offers(wish, key));
    for (const Place &front : {at::claude, at::codex, at::terminal})
        for (const bool other : {false, true}) {
            const KeyWish there = dictation(scene(front, {}, other), settings);
            CHECK(there.keys.size() == 4 && offers(there, there.now));
            for (const KeypadKey &key : wish.keys) CHECK(offers(there, key));
        }
    CHECK(dictation(scene(at::claude, {}, true), settings).now == french);
}

TEST(The_keypad_is_never_to_send_Enter_or_what_it_cannot_for_dictation) {
    for (const char *bad : {"Enter", "Ctrl+Enter", "", "nonsense", "Ctrl+A+B", "F13"}) {
        const Dictation settings{{{"claude", bad}}, {{"claude", bad}}, "attention"};
        for (const Place &front : {at::claude, at::terminal}) {
            const KeyWish wish = dictation(scene(front), settings);
            CHECK(wish.now == kNeutral && wish.keys == std::vector{kNeutral});
            CHECK(wish.realOnly == (front.name == "claude"));
        }
    }
}

TEST(A_terminal_has_the_keypad_send_the_key_of_the_tool_heard_from_last) {
    const Tool first = toolWith(kFirst, nullptr, "F8"), second = toolWith(kSecond, nullptr, "F9");
    const OtherTools with({&first, &second});
    const KeypadKey f8{kKeyboardMode, 0, 0x41}, f9{kKeyboardMode, 0, 0x42};
    CHECK(dictation(scene(at::terminal)).now == f8);
    const KeyWish wish = dictation(scene(at::terminal, {{"second", "x", Status::Running, 5}}));
    CHECK(wish.now == f9 && offers(wish, f8));
}

TEST(An_app_that_hears_only_a_real_key_is_sent_none) {
    Rig r;
    r.world.inFront = at::claude;  // the press came just before the keypad was given the real one
    r.press("ai-dictate", 1);
    CHECK(!r.memory.dictating.active());
    r.tick(2);
    r.release("ai-dictate", 3);
    CHECK(r.world.take().empty() && !r.memory.dictating.owes());

    r.world.inFront = at::none;  // the first press goes there, and the next one is the keypad's
    r.dictation.where = "claude";
    r.press("ai-dictate", 10);
    CHECK(r.world.take() == Log{"forward claude"});
    CHECK(!r.memory.dictating.active());
    r.world.inFront = at::claude;
    r.tick(10.1);
    r.release("ai-dictate", 11);
    CHECK(r.world.take().empty());

    r.world.inFront = at::none;  // it is the one used last
    r.dictation.where = "last";
    r.press("ai-dictate", 20);
    CHECK(r.world.take() == Log{"forward claude"});
}

TEST(The_app_that_the_keypad_dictated_in_counts_as_the_one_used_last) {
    Rig r;
    r.world.inFront = at::codex;
    r.press("ai-dictate", 10);
    r.release("ai-dictate", 11);
    r.world.inFront = at::none;
    r.dictation.where = "last";
    const auto goes = [&](double seen, double now) {
        r.world.keypadIn = {findTool("claude"), seen};
        r.world.take();
        r.press("ai-dictate", now);
        r.release("ai-dictate", now);
        return r.world.take();
    };
    CHECK(goes(5, 20) == Log{"forward codex"});  // that was before
    CHECK(goes(15, 30) == Log{"forward claude"});
}

TEST(An_app_that_the_keypad_dictated_in_and_that_is_closed_leaves_it_to_another) {
    for (const bool before : {false, true}) {  // whether Codex was dictated to
        Rig r;
        if (before) {
            r.world.inFront = at::codex;
            r.press("ai-dictate", 10);
            r.release("ai-dictate", 11);
            r.world.inFront = at::none;
        }
        r.world.keypadIn = {findTool("claude"), 15};
        r.world.open = {"codex"};
        r.world.take();
        r.press("ai-dictate", 20);
        const Log log = r.world.take();
        REQUIRE(!log.empty());
        CHECK(log.front() == "forward claude" && log.back() == "forward codex");
        CHECK(r.memory.dictating.active());
    }
}

TEST(A_terminal_that_is_gone_to_first_is_dictated_to_with_the_same_press) {
    Rig r;
    r.world.open = {"terminal"};
    r.world.all = {{"claude", "c", Status::Done, 9}};
    r.press("ai-dictate", 10);
    r.world.inFront = at::terminal;
    r.tick(10.1);
    CHECK(r.world.take() == Log{"forward claude", "forward terminal", "down Space"});
}

// Other tools than the two there are.

TEST(A_tool_with_nothing_optional_is_left_alone) {
    const Tool bare = toolWith(kBare);
    const OtherTools only({&bare});
    Rig r;
    r.world.open = {"bare", "terminal"};
    CHECK(r.pressed("ai-open", "bare").empty());
    CHECK(r.pressed("ai-new", "bare").empty());
    for (const char *where : {"attention", "last", "bare"}) {
        r.dictation.where = where;
        r.press("ai-dictate");
        CHECK(!r.memory.dictating.active());
        CHECK(r.world.take().empty());
    }
    r.world.inFront = at::terminal;  // no tool has a key there
    r.dictation.where = "attention";
    r.press("ai-dictate");
    CHECK(!r.memory.dictating.active());
    CHECK(r.world.take().empty());
    r.world.inFront = at::none;
    r.world.all = {{"bare", "x", Status::Attention, 1}};
    CHECK(r.pressed("ai-attention") == Log{"forward terminal"});  // it must be in one
    CHECK(r.turned("sessions", true) == Log{"forward terminal"});
}

TEST(An_app_without_links_or_dictation_is_only_brought_forward) {
    const AiApp app{.name = L"Plain", .programs = kPlainPrograms};
    const Tool plain = toolWith(kPlain, &app);
    const OtherTools with({&plain, findTool("claude")});
    Rig r;
    r.world.open.insert("plain");
    CHECK(findAction("ai-open", Kind::Key).offers(plain));
    CHECK(!findAction("ai-new", Kind::Key).offers(plain));
    CHECK(r.pressed("ai-open", "plain") == Log{"forward plain"});
    CHECK(r.pressed("ai-new", "plain").empty());
    r.world.all = {{"plain", "x", Status::Attention, 1}};
    CHECK(r.pressed("ai-attention") == Log{"forward plain"});
    r.world.all.clear();
    r.world.inFront = "plain";  // it cannot be dictated to, so as with any other app in front
    r.press("ai-dictate");
    CHECK(r.world.take() == Log{"forward claude"});
}

TEST(A_terminal_gets_the_key_of_the_tool_heard_from_last) {
    const Tool first = toolWith(kFirst, nullptr, "F8"), second = toolWith(kSecond, nullptr, "F9"),
               bare = toolWith(kBare);
    const OtherTools with({&bare, &first, &second});
    const auto said = [](std::vector<SessionInfo> sessions, Dictation dictation = {}) {
        Rig r;
        r.world.inFront = at::terminal;
        r.world.all = std::move(sessions);
        r.dictation = std::move(dictation);
        r.press("ai-dictate");
        return r.world.take();
    };
    CHECK(said({}) == Log{"down F8"});  // the first that has one
    CHECK(said({{"bare", "x", Status::Running, 9}}) == Log{"down F8"});
    CHECK(said({{"first", "x", Status::Attention, 1}, {"second", "x", Status::Running, 5},
                {"bare", "x", Status::Running, 9}}) == Log{"down F9"});
    CHECK(said({{"second", "x", Status::Attention, 1}, {"first", "x", Status::Running, 5}}) == Log{"down F8"});
    CHECK(said({}, {{}, {{"first", "F7"}}, "attention"}) == Log{"down F7"});
    CHECK(said({}, {{{"first", "F7"}}, {}, "attention"}) == Log{"down F8"});  // that is its app's
}

TEST(An_app_of_two_tools_has_one_shortcut_however_it_came_to_the_front) {
    const AiApp app{.name = L"App", .programs = kShared, .dictation = "F8"}, silent{.name = L"App", .programs = kShared};
    const Tool first = toolWith(kFirst, &app), second = toolWith(kSecond, &app), mute = toolWith(kPlain, &silent);
    for (const auto &tools : {std::vector{&first, &second}, std::vector{&mute, &first, &second}}) {
        const OtherTools with({tools.begin(), tools.end()});
        const char *front = tools.front()->hook->id.data();  // as whatever is in front is said to be the first's
        CHECK(dictationOwner(second) == &first && dictationOwner(first) == &first);
        Rig r;
        r.world.open = {"second"};
        r.dictation.apps["first"] = "F9";
        r.dictation.where = "second";
        r.press("ai-dictate", 1);
        r.world.inFront = front;
        r.tick(1.1);
        CHECK(r.world.take() == Log{"forward second", "down F9"});
        r.release("ai-dictate", 2);
        r.world.take();
        r.press("ai-dictate", 3);  // it is in front now
        CHECK(r.world.take() == Log{"down F9"});
    }
}

TEST(A_stop_is_kept_while_another_program_of_the_tool_in_front_is_there) {
    const AiApp one{.name = L"One", .programs = kOwnAndShared};
    const AiApp two{.name = L"Two", .programs = kShared, .dictation = "F9", .listening = Listening::Tapped};
    const Tool first = toolWith(kFirst, &one), second = toolWith(kSecond, &two);
    const OtherTools with({&first, &second});
    const Place shared{"first", L"shared.exe"}, own{"first", L"own.exe"};
    Rig r;
    r.world.open = {"second"};
    r.dictation.where = "second";
    r.press("ai-dictate", 1);
    r.world.inFront = own;
    r.tick(1.1);
    CHECK(r.world.take() == Log{"forward second"});  // not there yet
    r.world.inFront = shared;
    r.tick(1.2);
    CHECK(r.world.take() == tapped("F9"));
    r.world.inFront = at::none;
    r.release("ai-dictate", 2);
    r.world.inFront = own;
    r.world.process = 2;
    r.tick(3);
    CHECK(r.world.take().empty());
    CHECK(r.memory.dictating.owes());
    r.world.inFront = shared;
    r.world.process = 1;
    r.tick(4);
    CHECK(r.world.take() == tapped("F9"));
    CHECK(!r.memory.dictating.owes());
}

TEST(A_stop_is_for_the_program_that_got_the_first_tap) {
    const AiApp app{.name = L"App", .programs = kOwnAndShared, .dictation = "F9", .listening = Listening::Tapped};
    const Tool tool = toolWith(kFirst, &app);
    const OtherTools with({&tool});
    const Place shared{"first", L"shared.exe"}, own{"first", L"own.exe"};
    Rig r;
    r.world.inFront = shared;
    r.press("ai-dictate", 1);
    CHECK(r.world.take() == tapped("F9"));
    r.world.inFront = own;
    r.world.process = 2;
    r.release("ai-dictate", 2);
    CHECK(r.world.take().empty());
    CHECK(r.memory.dictating.owes());
    r.world.inFront = shared;
    r.world.process = 1;
    r.tick(3);
    CHECK(r.world.take() == tapped("F9"));
    CHECK(!r.memory.dictating.owes());
}

TEST(A_shortcut_goes_only_to_a_program_that_listens) {
    const AiApp one{.name = L"One", .programs = kOwnAndShared}, two{.name = L"Two", .programs = kShared, .dictation = "F9"};
    const Tool first = toolWith(kFirst, &one), second = toolWith(kSecond, &two);
    const OtherTools with({&first, &second});
    Rig r;
    r.world.open = {"second"};
    r.dictation.where = "second";
    r.world.inFront = Place{"first", L"own.exe"};
    r.press("ai-dictate", 1);
    CHECK(r.world.take() == Log{"forward second"});
    r.world.inFront = Place{"first", L"shared.exe"};
    r.tick(1.1);
    CHECK(r.world.take() == Log{"down F9"});
}

TEST(Two_apps_still_listening_are_each_told_to_stop) {
    const AiApp one{.name = L"One", .programs = kShared, .dictation = "F8", .listening = Listening::Tapped};
    const AiApp two{.name = L"Two", .programs = kOwn, .dictation = "F9", .listening = Listening::Tapped};
    const Tool first = toolWith(kFirst, &one), second = toolWith(kSecond, &two);
    const OtherTools with({&first, &second});
    Rig r;
    for (const char *app : {"first", "second"}) {
        r.world.inFront = app;
        r.press("ai-dictate", 1);
        r.world.inFront = at::none;
        r.release("ai-dictate", 2);
    }
    r.world.take();
    r.world.inFront = "first";
    r.tick(3);
    CHECK(r.world.take() == tapped("F8"));
    CHECK(r.memory.dictating.owes());
    r.world.inFront = "second";
    r.tick(4);
    CHECK(r.world.take() == tapped("F9"));
    CHECK(!r.memory.dictating.owes());
}

TEST(Switch_mode_sends_the_key_that_the_tool_in_front_has_for_it) {
    Rig r;
    CHECK(r.pressed("ai-mode").empty());  // nothing in front that could take it
    r.world.inFront = at::terminal;
    CHECK(r.pressed("ai-mode") == tapped("Shift+Tab"));  // Claude Code's, the only tool that has one there
    for (const Place &app : {at::claude, at::codex}) {  // neither app is known to have one
        r.world.inFront = app;
        CHECK(r.pressed("ai-mode").empty());
    }
    const Action &mode = findAction("ai-mode", Kind::Key);
    CHECK(!mode.keys && !mode.sent);  // one for each press: a held key would run through the modes
}

TEST(Switch_mode_in_an_app_sends_that_apps_own_key) {
    AiApp app{.name = L"Plain", .programs = kPlainPrograms};
    app.modeKey = "Alt+M";
    const Tool plain = toolWith(kPlain, &app);
    const OtherTools with({&plain, findTool("claude")});
    Rig r;
    r.world.inFront = Place("plain");
    CHECK(r.pressed("ai-mode") == tapped("Alt+M"));
}

TEST(Switch_mode_in_a_terminal_is_for_the_tool_heard_from_last_that_has_a_key) {
    Tool first = toolWith(kFirst), second = toolWith(kSecond);
    const Tool bare = toolWith(kBare);
    first.modeKey = "Alt+M";
    second.modeKey = "Shift+Tab";
    const OtherTools with({&bare, &first, &second});
    Rig r;
    r.world.inFront = at::terminal;
    CHECK(r.pressed("ai-mode") == tapped("Alt+M"));  // none was heard from: the first that has one
    r.world.all = {{"first", "a", Status::Running, 1}, {"second", "b", Status::Running, 2},
                   {"bare", "c", Status::Running, 3}};
    CHECK(r.pressed("ai-mode") == tapped("Shift+Tab"));
}

TEST(Switch_mode_does_nothing_where_no_tool_has_a_key) {
    const Tool bare = toolWith(kBare);
    const OtherTools with({&bare});
    Rig r;
    r.world.inFront = at::terminal;
    CHECK(r.pressed("ai-mode").empty());
}

TEST(Switch_mode_never_sends_Enter_or_what_it_cannot_read) {
    for (const char *key : {"Enter", "Ctrl+Enter", "no key at all", ""}) {
        Tool first = toolWith(kFirst);
        first.modeKey = key;
        const OtherTools with({&first});
        Rig r;
        r.world.inFront = at::terminal;
        CHECK(r.pressed("ai-mode").empty());
    }
}
