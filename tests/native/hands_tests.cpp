// What becomes of a key that was pressed. The hotkeys are pretended, and the World only records.
#include <windows.h>

#include <atomic>
#include <functional>
#include <memory>
#include <set>
#include <string>

#include "app/hands.h"
#include "check.h"
#include "other_tools.h"
#include "recorder.h"

namespace {

constexpr int kLeft = static_cast<int>(Control::Left), kMiddle = static_cast<int>(Control::Middle),
              kRight = static_cast<int>(Control::Right), kPress = static_cast<int>(Control::Press),
              kTurnLeft = static_cast<int>(Control::TurnLeft), kTurnRight = static_cast<int>(Control::TurnRight);
constexpr unsigned kAll = (1u << kKeys) - 1;

struct Hotkeys : Grabber {
    std::set<int> grabbed, elsewhere, down;  // elsewhere: another program has it
    int tries = 0;
    bool grab(int key) override {
        ++tries;
        return !elsewhere.contains(key) && grabbed.insert(key).second;
    }
    void letGo(int key) override { grabbed.erase(key); }
    bool held(int key) override { return down.contains(key); }
};

Keys chosen() {
    Keys keys;
    keys.left.action = "copy";
    keys.middle.action = "ai-dictate";
    keys.right.action = "ai-stop";
    keys.turn.action = "scroll";
    return keys;
}

struct Rig {
    ClaudeHearsPrograms with;
    Recorder world;
    Hotkeys hotkeys;
    Bindings bindings{world, hotkeys};
    Rig() {
        world.inFront = at::claude;
        bindings.set(chosen(), kAll);
    }
    void dictate(double now = 0) {
        hotkeys.down.insert(kMiddle);
        bindings.pressed(kMiddle, now);
    }
};

}  // namespace

TEST(Bindings_take_the_keys_that_have_an_action) {
    Rig d;
    CHECK(d.hotkeys.grabbed == std::set{kLeft, kMiddle, kRight, kTurnLeft, kTurnRight});  // the press is its own
    d.bindings.set(chosen(), 1u << kLeft);
    CHECK(d.hotkeys.grabbed == std::set{kLeft});
    Keys keys = chosen();
    keys.left.action = "none";
    d.bindings.set(keys, 1u << kLeft);
    CHECK(d.hotkeys.grabbed == std::set{kLeft});  // or its key would reach the app in front
    keys.left.action = "from-a-later-version";
    d.bindings.set(keys, 1u << kLeft);
    CHECK(d.hotkeys.grabbed.empty());
    CHECK(!d.bindings.problem());
}

TEST(Bindings_do_the_action_of_the_control) {
    Rig d;
    d.bindings.pressed(kLeft, 0);
    CHECK(d.world.take() == tapped("Ctrl+C"));
    d.bindings.pressed(kRight, 0);
    CHECK(d.world.take() == tapped("Esc"));
    d.bindings.pressed(kTurnLeft, 0);
    d.bindings.pressed(kTurnRight, 0);
    CHECK(d.world.take() == Log{"wheel 3", "wheel -3"});
    CHECK(!d.bindings.busy());
    for (const int key : {kPress, -1, kKeys, 1000}) d.bindings.pressed(key, 0);
    CHECK(d.world.take().empty());
    d.bindings.set(chosen(), 0);
    d.bindings.pressed(kLeft, 0);  // was already on its way
    CHECK(d.world.take().empty());
}

TEST(Bindings_say_why_a_key_did_nothing_but_not_over_and_over) {
    const Log told{"tell Stop works only while an AI app, a terminal, VS Code or Cursor is in front."};
    Rig d;
    d.world.inFront = at::none;
    d.bindings.pressed(kRight, 100);
    CHECK(d.world.take() == told);
    d.bindings.pressed(kRight, 109);
    CHECK(d.world.take().empty());
    d.bindings.pressed(kRight, 111);  // counted from when it was last said
    CHECK(d.world.take() == told);
    d.world.inFront = at::claude;
    d.bindings.pressed(kRight, 112);
    CHECK(d.world.take() == tapped("Esc"));

    Keys keys = chosen();
    keys.left.action = "ai-attention";
    keys.press = {"open", "C:\\gone.txt", ""};
    d.bindings.set(keys, kAll);
    d.world.inFront = at::none;
    d.bindings.pressed(kRight, 122);
    d.bindings.pressed(kLeft, 122);  // another reason is said at once
    CHECK(d.world.take().size() == 2);
    d.bindings.pressed(kRight, 123);  // and the first is not said again for that
    CHECK(d.world.take().empty());
    d.world.opens = false;
    d.bindings.pressed(kPress, 123);
    CHECK(d.world.take() == Log{"open C:\\gone.txt", "tell What you chose to open could not be opened."});
    CHECK(d.bindings.problem());  // which the window goes on showing
    d.bindings.setObserver([](int) {});
    d.bindings.pressed(kRight, 200);
    CHECK(d.world.take().empty());
}

TEST(Bindings_find_the_release) {
    Rig d;
    d.dictate(1);
    CHECK(d.bindings.busy());
    d.bindings.tick(1.1);
    CHECK(d.world.take() == Log{"down RightCtrl"});
    d.bindings.pressed(kMiddle, 1.2);  // the keyboard's repeat of a key still held
    CHECK(d.world.take().empty());
    d.hotkeys.down.clear();
    d.bindings.tick(2);
    CHECK(d.world.take() == Log{"up RightCtrl"});
    CHECK(!d.bindings.busy());
}

TEST(Bindings_do_not_begin_to_dictate_once_the_key_is_let_go) {
    Rig d;
    d.world.inFront = at::none;
    d.dictate(1);
    CHECK(d.world.take() == Log{"forward claude"});
    CHECK(d.bindings.busy());
    d.hotkeys.down.clear();
    d.world.inFront = at::claude;  // both since the last look
    d.bindings.tick(1.1);
    CHECK(d.world.take().empty());
    CHECK(!d.bindings.busy());
}

// So that the keypad does not take the key away in the middle.
TEST(Bindings_tell_which_control_is_held_for_dictation) {
    Rig d;
    d.dictate(1);
    CHECK(d.world.held == kMiddle);
    d.hotkeys.down.clear();
    d.bindings.tick(2);
    CHECK(d.world.held == -1);
    d.world.inFront = at::none;
    d.dictate(3);
    CHECK(d.world.held == kMiddle);  // while it waits for the app too
    d.bindings.releaseAll();
    CHECK(d.world.held == -1);
    d.world.open.clear();
    d.dictate(4);
    CHECK(d.world.held == -1);  // it did not begin
    d.bindings.pressed(kLeft, 5);
    CHECK(d.world.held == -1);
}

TEST(Bindings_do_nothing_for_a_press_that_came_just_before_the_real_key) {
    Rig d;
    d.with.app.realKeyOnly = true;
    d.dictate(1);
    CHECK(!d.bindings.busy() && !d.bindings.owing() && d.world.held == -1);
    d.bindings.tick(2);
    d.hotkeys.down.clear();
    d.bindings.tick(3);
    CHECK(d.world.take().empty());
}

// One that the keypad has begun to send by itself, and one that it no longer does.
TEST(Bindings_do_no_action_that_the_keypad_does) {
    Rig d;
    Keys keys;
    keys.left.action = "copy";
    d.bindings.set(keys, 1u << kLeft);  // it cannot, for once
    d.bindings.pressed(kLeft, 1);
    CHECK(d.world.take() == Log{"down Ctrl+C", "up Ctrl+C"});
    d.bindings.set(keys, 0);
    d.bindings.pressed(kLeft, 2);  // on its way before that
    CHECK(d.world.take().empty());
    CHECK(d.hotkeys.grabbed.empty());
    d.bindings.set(keys, 1u << kLeft);
    d.bindings.pressed(kLeft, 3);
    CHECK(d.world.take() == Log{"down Ctrl+C", "up Ctrl+C"});
}

TEST(Bindings_end_what_has_run_too_long) {
    Rig d;
    d.dictate(1);
    d.world.take();
    d.bindings.tick(302);
    CHECK(d.world.take() == Log{"up RightCtrl"});
    CHECK(!d.bindings.busy());  // though the key is still down
}

TEST(Bindings_are_not_busy_if_dictation_could_not_begin) {
    Rig d;
    d.world.inFront = at::none;
    d.world.open.clear();
    d.dictate();
    CHECK(!d.bindings.busy());
}

TEST(Bindings_let_go_of_what_is_held) {
    const std::function<void(Rig &)> ways[] = {
        [](Rig &d) { d.bindings.releaseAll(); },
        [](Rig &d) { d.bindings.set(chosen(), 0); },           // the keypad has gone, or its keys are back
        [](Rig &d) { d.bindings.set(chosen(), kAll & ~(1u << kMiddle)); },
        [](Rig &d) {
            Keys keys = chosen();
            keys.middle.action = "paste";
            d.bindings.set(keys, kAll);
        },
        [](Rig &d) {
            Keys keys = chosen();
            keys.dictation.apps["claude"] = "F9";
            d.bindings.set(keys, kAll);
        },
        [](Rig &d) { d.bindings.setObserver([](int) {}); },
    };
    for (const auto &way : ways) {
        Rig d;
        d.dictate();
        CHECK(d.world.take() == Log{"down RightCtrl"});
        way(d);
        CHECK(d.world.take() == Log{"up RightCtrl"});
        CHECK(!d.bindings.busy());
        d.bindings.tick(1);
        d.bindings.releaseAll();
        CHECK(d.world.take().empty());
    }
    Rig same;
    same.dictate();
    same.world.take();
    same.bindings.set(chosen(), kAll);  // nothing has changed
    CHECK(same.world.take().empty());
    CHECK(same.bindings.busy());
    same.bindings.set(chosen(), 1u << kMiddle);  // nor has the control that is held
    CHECK(same.world.take().empty());
    CHECK(same.bindings.busy());
}

TEST(Bindings_let_one_dictation_end_before_the_next) {
    Rig d;
    Keys keys = chosen();
    keys.left.action = "ai-dictate";
    d.bindings.set(keys, kAll);
    d.dictate();
    d.hotkeys.down.insert(kLeft);
    d.bindings.pressed(kLeft, 1);
    CHECK(d.world.take() == Log{"down RightCtrl", "up RightCtrl", "down RightCtrl"});
    d.hotkeys.down.erase(kMiddle);
    d.bindings.tick(2);
    CHECK(d.world.take().empty());  // the left key still dictates
    d.hotkeys.down.clear();
    d.bindings.tick(3);
    CHECK(d.world.take() == Log{"up RightCtrl"});
}

TEST(Bindings_let_go_before_another_action) {
    Rig d;
    d.dictate();
    d.bindings.pressed(kRight, 1);
    CHECK(d.world.take() == Log{"down RightCtrl", "up RightCtrl", "down Esc", "up Esc"});  // not Ctrl+Esc
    CHECK(!d.bindings.busy());
    d.bindings.tick(2);
    CHECK(d.world.take().empty());

    Keys keys = chosen();
    keys.left.action = "none";
    d.bindings.set(keys, kAll);
    d.dictate(3);
    d.bindings.pressed(kLeft, 4);  // a key that does nothing disturbs nothing
    CHECK(d.world.take() == Log{"down RightCtrl"});
    CHECK(d.bindings.busy());
}

// Which they did not press and so do not hold.
TEST(Bindings_let_go_of_what_the_keypad_holds_before_another_action) {
    Rig d;
    for (const auto &[key, sent] : {std::pair{kRight, tapped("Esc")}, std::pair{kTurnRight, Log{"wheel -3"}}}) {
        d.world.lentDown = true;
        d.bindings.pressed(key, 1);
        Log wanted{"let go"};  // or it would be Ctrl+Esc, and a zoom
        wanted.insert(wanted.end(), sent.begin(), sent.end());
        CHECK(d.world.take() == wanted);
    }
    Keys keys = chosen();
    keys.left.action = "none";
    d.bindings.set(keys, kAll);
    d.world.lentDown = true;
    d.bindings.pressed(kLeft, 2);
    CHECK(d.world.take().empty());
}

// The key that the keypad holds for Claude's dictation is Ctrl. Accept must not take it for one that the user holds.
TEST(Bindings_let_go_of_the_keypads_own_key_before_Accept_asks_what_is_held) {
    Rig d;
    Keys keys = chosen();
    keys.left.action = "ai-accept";
    d.bindings.set(keys, kAll);
    d.world.take();
    d.world.lentDown = d.world.lentModifier = true;
    d.bindings.pressed(kLeft, 1);
    CHECK(d.world.take() == Log{"let go", "down Enter", "up Enter"});
}

TEST(Bindings_try_a_release_again_until_Windows_takes_it) {
    Rig d;
    d.dictate(1);
    d.world.delivers = false;
    d.hotkeys.down.clear();
    d.bindings.tick(2);
    CHECK(!d.bindings.busy());
    CHECK(d.bindings.owing());
    d.world.take();
    d.world.delivers = true;
    d.bindings.tick(3);
    CHECK(d.world.take() == Log{"up RightCtrl"});
    CHECK(!d.bindings.owing());
}

TEST(Bindings_report_a_key_another_program_has) {
    Rig d;
    d.hotkeys.elsewhere = {kLeft};
    d.bindings.set(chosen(), 0);
    d.bindings.set(chosen(), kAll);
    REQUIRE(d.bindings.problem());
    CHECK(d.bindings.problem()->find("F21 (left key)") != std::string::npos);
    CHECK(d.bindings.problem()->find("middle") == std::string::npos);
    d.bindings.pressed(kRight, 0);
    CHECK(d.world.take() == tapped("Esc"));  // the others work
    d.bindings.pressed(kLeft, 0);
    CHECK(d.world.take().empty());
    d.hotkeys.elsewhere.clear();
    d.bindings.set(chosen(), kAll);  // tried again
    CHECK(!d.bindings.problem());
    CHECK(d.hotkeys.grabbed.contains(kLeft));
    d.hotkeys.elsewhere = {kLeft};
    const int tries = d.hotkeys.tries;
    d.bindings.set(chosen(), kAll);
    CHECK(d.hotkeys.tries == tries);
}

TEST(Bindings_report_what_could_not_be_opened_until_the_next_press) {
    Rig d;
    Keys keys = chosen();
    keys.left = {"open", "C:\\secret.txt", ""};
    d.bindings.set(keys, kAll);
    d.world.opens = false;
    d.bindings.pressed(kLeft, 0);
    REQUIRE(d.bindings.problem());
    CHECK(d.bindings.problem()->find("secret") == std::string::npos);
    d.bindings.pressed(kRight, 0);
    CHECK(!d.bindings.problem());

    d.bindings.pressed(kLeft, 0);
    d.bindings.set(keys, kAll);  // nothing has changed
    CHECK(d.bindings.problem());
    keys.left.value = "C:\\right.txt";
    d.bindings.set(keys, kAll);
    CHECK(!d.bindings.problem());
    d.bindings.pressed(kLeft, 0);
    CHECK(d.bindings.problem());
    d.bindings.set({}, 0);
    CHECK(!d.bindings.problem());
}

TEST(Bindings_only_show_presses_to_an_observer) {
    Rig d;
    std::vector<int> seen;
    d.bindings.setObserver([&](int key) { seen.push_back(key); });
    d.bindings.pressed(kLeft, 0);
    d.dictate();
    CHECK(seen == std::vector{kLeft, kMiddle});
    CHECK(d.world.take().empty());
    CHECK(!d.bindings.busy());
    d.bindings.setObserver(nullptr);
    d.bindings.pressed(kLeft, 0);
    CHECK(d.world.take() == tapped("Ctrl+C"));
}

TEST(Bindings_pass_on_how_long_a_press_waited) {
    Rig d;
    Keys keys = chosen();
    keys.left.action = "ai-accept";
    d.bindings.set(keys, kAll);
    d.world.take();
    d.bindings.pressed(kLeft, 10, 0.6);
    CHECK(d.world.take() == Log{"tell That press of Accept reached Tapalight more than half a second late, so it "
                                "pressed nothing. Press it again if you still mean it."});
    d.bindings.pressed(kLeft, 11, 0.1);
    CHECK(d.world.take() == tapped("Enter"));
    d.bindings.pressed(kLeft, 12);  // not said: it did not wait
    CHECK(d.world.take() == tapped("Enter"));
}

// The thread. Its window is this process's own, and takes no real hotkey.

namespace {

struct Bench {
    ClaudeHearsPrograms with;
    std::shared_ptr<Recorder> world = std::make_shared<Recorder>();
    std::shared_ptr<std::atomic<bool>> down = std::make_shared<std::atomic<bool>>(false);
    std::shared_ptr<std::atomic<int>> grabbed = std::make_shared<std::atomic<int>>(0);

    struct Pretended : Grabber {
        std::shared_ptr<std::atomic<bool>> down;
        std::shared_ptr<std::atomic<int>> grabbed;
        bool grab(int) override { return ++*grabbed; }
        void letGo(int) override { --*grabbed; }
        bool held(int) override { return *down; }
    };

    Hands hands{world, [down = down, grabbed = grabbed](HWND) {
                    auto made = std::make_unique<Pretended>();
                    made->down = down;
                    made->grabbed = grabbed;
                    return made;
                }};

    Bench() { world->inFront = at::claude; }

    static HWND window() {
        for (HWND at = nullptr; (at = FindWindowExW(HWND_MESSAGE, at, L"Tapalight.Keys", nullptr));) {
            DWORD process = 0;
            GetWindowThreadProcessId(at, &process);
            if (process == GetCurrentProcessId()) return at;
        }
        return nullptr;
    }
    // Returns once the thread has handled it, so that what it recorded can be read.
    static void press(int key) {
        REQUIRE(window());
        SendMessageW(window(), WM_HOTKEY, static_cast<WPARAM>(key), 0);
    }
};

bool soon(const std::function<bool()> &holds) {
    for (int i = 0; i < 200 && !holds(); i++) Sleep(10);
    return holds();
}

}  // namespace

TEST(Hands_do_what_the_keys_say) {
    Bench b;
    b.hands.set(chosen(), kAll);
    REQUIRE(soon([&] { return *b.grabbed == 5; }));
    b.press(kLeft);
    CHECK(b.world->take() == tapped("Ctrl+C"));
    b.press(kLeft + kKeys * 2);  // with Ctrl held
    CHECK(b.world->take() == tapped("Ctrl+C"));
    b.press(kKeys * 16 + kLeft);
    CHECK(b.world->take().empty());
}

TEST(Hands_find_the_release_by_themselves) {
    Bench b;
    b.hands.set(chosen(), kAll);
    REQUIRE(soon([&] { return *b.grabbed == 5; }));
    *b.down = true;
    b.press(kMiddle);
    Sleep(100);
    b.press(kPress);  // which does nothing, but waits for the thread
    CHECK(b.world->take() == Log{"down RightCtrl"});
    *b.down = false;
    Sleep(200);
    b.press(kPress);
    CHECK(b.world->take() == Log{"up RightCtrl"});
}

TEST(Hands_try_a_release_again_by_themselves) {
    Bench b;
    b.hands.set(chosen(), kAll);
    REQUIRE(soon([&] { return *b.grabbed == 5; }));
    *b.down = true;
    b.press(kMiddle);
    b.world->delivers = false;
    b.hands.releaseAll();
    CHECK(b.world->take() == Log{"down RightCtrl", "up RightCtrl"});
    b.world->delivers = true;
    Sleep(600);
    b.press(kPress);
    CHECK(b.world->take() == Log{"up RightCtrl"});
}

TEST(Hands_try_an_owed_release_again_before_they_end) {
    Bench b;
    b.hands.set(chosen(), kAll);
    REQUIRE(soon([&] { return *b.grabbed == 5; }));
    *b.down = true;
    b.press(kMiddle);
    b.world->delivers = false;
    b.hands.releaseAll();
    b.world->take();
    b.hands.stop();  // within its second
    CHECK(b.world->take().size() >= 3);
}

TEST(Hands_let_go_when_asked_and_when_they_end) {
    Bench b;
    b.hands.set(chosen(), kAll);
    REQUIRE(soon([&] { return *b.grabbed == 5; }));
    *b.down = true;
    b.press(kMiddle);
    b.hands.releaseAll();  // waits
    CHECK(b.world->take() == Log{"down RightCtrl", "up RightCtrl"});
    b.press(kMiddle);
    b.hands.stop();
    CHECK(b.world->take() == Log{"down RightCtrl", "up RightCtrl"});
    CHECK(*b.grabbed == 0);
    CHECK(!b.window());
    b.hands.set(chosen(), kAll);  // nothing any more
    b.hands.releaseAll();
    b.hands.stop();
    CHECK(*b.grabbed == 0);
}

TEST(Hands_show_presses_to_an_observer) {
    Bench b;
    b.hands.set(chosen(), kAll);
    REQUIRE(soon([&] { return *b.grabbed == 5; }));
    const auto seen = std::make_shared<std::atomic<int>>(-1);
    b.hands.setObserver([seen](int key) { *seen = key; });
    b.press(kPress);  // the observer was posted before it, but a sent message overtakes
    REQUIRE(soon([&] {
        b.press(kLeft);
        return *seen == kLeft;
    }));
    b.world->take();
    b.press(kLeft);
    CHECK(b.world->take().empty());
}

namespace {

// Opening something may run a message loop inside the shell.
struct Pumping : Recorder {
    std::function<void()> inside;
    bool openTarget(const std::string &target) override {
        inside();
        return Recorder::openTarget(target);
    }
    bool openLink(const std::string &uri) override {
        if (inside) inside();
        return Recorder::openLink(uri);
    }
};

// No key can be pressed for want of memory.
struct OutOfMemory : Pumping {
    void down(const tl::Chord &) override { throw std::bad_alloc(); }
};

// As Rig, but a key can be pressed while something is being opened. The left key opens.
struct Nested {
    ClaudeHearsPrograms with;
    Pumping world;
    Hotkeys hotkeys;
    Bindings bindings{world, hotkeys};
    Nested() {
        world.inFront = at::claude;
        Keys keys = chosen();
        keys.left = {"open", "C:\\x", ""};
        bindings.set(keys, kAll);
    }
};

}  // namespace

TEST(Bindings_do_Stop_at_once_while_something_is_being_opened) {
    Nested d;
    int depth = 0;
    d.world.inside = [&] {
        if (depth++) return;      // an opening inside the opening must fail the test, not end it
        d.world.lentDown = true;  // pressed since the opening began
        d.bindings.pressedMeanwhile(kRight, 1);
        d.bindings.pressedMeanwhile(kTurnLeft, 1);  // the dial is ignored
        d.bindings.pressedMeanwhile(kLeft, 1);      // and so is another opening
        for (const int key : {kPress, -1, kKeys, 1000}) d.bindings.pressedMeanwhile(key, 1);
    };
    d.bindings.pressed(kLeft, 1);
    CHECK(d.world.take() == Log{"let go", "down Esc", "up Esc", "open C:\\x"});  // not Ctrl+Esc, and before it opened
}

TEST(Bindings_keep_what_the_other_action_says_apart_from_a_Stop_meanwhile) {
    Nested d;
    d.world.inFront = at::none;
    d.world.opens = false;
    d.world.inside = [&] { d.bindings.pressedMeanwhile(kRight, 1); };
    d.bindings.pressed(kLeft, 1);
    CHECK(d.world.take() == Log{"tell Stop works only while an AI app, a terminal, VS Code or Cursor is in front.",
                                "open C:\\x", "tell What you chose to open could not be opened."});
    REQUIRE(d.bindings.problem());
    CHECK(*d.bindings.problem() == "What you chose to open could not be opened.");
    d.bindings.pressed(kRight, 2);  // the same within ten seconds is not said again
    CHECK(d.world.take().empty());
}

TEST(Stop_during_the_opening_cancels_dictation_even_while_the_key_is_still_held) {
    Nested d;
    d.world.inFront = at::editor;
    d.world.all = {{"claude", "c", Status::Attention, 1}};
    d.world.inside = [&] { d.bindings.pressedMeanwhile(kRight, 1); };
    d.hotkeys.down.insert(kMiddle);
    d.bindings.pressed(kMiddle, 1);
    CHECK(d.world.take() == Log{"down Esc", "up Esc", "link claude://code/needs-input"});
    CHECK(d.world.held == -1 && d.world.cue.state == Voice::Off);
    d.world.inFront = at::claude;
    d.bindings.tick(1.1);
    CHECK(d.world.take().empty());
    d.hotkeys.down.clear();
    d.bindings.tick(2);
    CHECK(d.world.take().empty());
    CHECK(!d.bindings.busy());
    d.hotkeys.down.insert(kMiddle);
    d.bindings.pressed(kMiddle, 3);
    CHECK(d.world.take() == Log{"down RightCtrl"});
    d.bindings.releaseAll();
    CHECK(d.world.take() == Log{"up RightCtrl"});
}

TEST(dictation_feedback_follows_the_shortcut_and_a_deferred_stop) {
    Rig d;
    d.world.inFront = at::none;
    d.world.all = {{"codex", "a", Status::Attention, 1}};
    d.dictate(1);
    CHECK(d.world.cue == DictationCue{kMiddle, Voice::Ready});
    d.world.inFront = at::codex;
    d.bindings.tick(1.2);
    CHECK(d.world.cue == DictationCue{kMiddle, Voice::Active});
    d.world.inFront = at::editor;
    d.hotkeys.down.clear();
    d.bindings.tick(1.4);
    CHECK(d.world.cue == DictationCue{kMiddle, Voice::Return});
    d.world.inFront = at::codex;
    d.bindings.tick(2);
    CHECK(d.world.cue == DictationCue{});
    CHECK(!d.bindings.owing());
}

TEST(a_tray_visit_uses_the_session_and_the_accept_guard_even_if_the_dial_is_unassigned) {
    Rig d;
    Keys keys = chosen();
    keys.left.action = "ai-accept";
    d.bindings.set(keys, kAll);
    const SessionInfo target{"codex", "chosen", Status::Attention, 0};
    d.world.all = {{"codex", "new", Status::Attention, 2}, target};
    d.bindings.visit(target, true, 4);
    CHECK(d.world.take() == Log{"link codex://threads/chosen"});
    d.bindings.pressed(kLeft, 4.5);
    CHECK(d.world.take() == Log{"tell Accept pressed nothing. Check the chat before pressing Accept again."});
    d.world.all[1].status = Status::Running;
    d.bindings.visit(target, true, 6);
    CHECK(d.world.take() == Log{"tell That chat changed. Open the tray menu again to see the current list."});
    d.bindings.visit(target, false, 7);
    CHECK(d.world.take() == Log{"link codex://threads/chosen"});
    d.world.all.pop_back();
    d.bindings.visit(target, false, 20);
    CHECK(d.world.take() == Log{"tell That chat changed. Open the tray menu again to see the current list."});
}

TEST(Bindings_throw_nothing_through_what_is_opening_when_a_Stop_meanwhile_fails) {
    OutOfMemory world;
    Hotkeys hotkeys;
    Bindings bindings{world, hotkeys};
    world.inFront = at::claude;
    Keys keys = chosen();
    keys.left = {"open", "C:\\x", ""};
    bindings.set(keys, kAll);
    world.inside = [&] { bindings.pressedMeanwhile(kRight, 1); };
    bindings.pressed(kLeft, 1);
    CHECK(world.take() == Log{"open C:\\x"});
}

TEST(Hands_put_off_what_arrives_while_something_is_being_opened) {
    const auto world = std::make_shared<Pumping>();
    Bench b;
    b.hands.stop();
    Hands hands(world, [&](HWND) {
        auto made = std::make_unique<Bench::Pretended>();
        made->down = b.down;
        made->grabbed = b.grabbed;
        return made;
    });
    Keys keys = chosen();
    keys.left = {"open", "C:\\x", ""};
    hands.set(keys, kAll);
    REQUIRE(soon([&] { return *b.grabbed == 5; }));
    std::atomic<int> during = -1;
    world->inside = [&] {
        hands.set(keys, 0);
        MSG message;
        for (int i = 0; i < 5; i++, Sleep(10))
            while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
        SendMessageW(b.window(), WM_HOTKEY, static_cast<WPARAM>(kTurnLeft), 0);
        during = b.grabbed->load();
    };
    b.press(kLeft);
    CHECK(during == 5);
    CHECK(*b.grabbed == 0);
    CHECK(world->take() == Log{"open C:\\x"});
}

TEST(Hands_do_Stop_at_once_while_something_is_being_opened) {
    const auto world = std::make_shared<Pumping>();
    Bench b;
    b.hands.stop();
    Hands hands(world, [&](HWND) {
        auto made = std::make_unique<Bench::Pretended>();
        made->down = b.down;
        made->grabbed = b.grabbed;
        return made;
    });
    world->inFront = at::claude;
    Keys keys = chosen();
    keys.left = {"open", "C:\\x", ""};
    hands.set(keys, kAll);
    REQUIRE(soon([&] { return *b.grabbed == 5; }));
    world->inside = [&] {  // on the thread of the keys, as the shell's own loop is
        PostMessageW(b.window(), WM_HOTKEY, static_cast<WPARAM>(kRight + kKeys * 2), 0);   // Stop, with Ctrl held
        PostMessageW(b.window(), WM_HOTKEY, static_cast<WPARAM>(kTurnLeft), 0);
        PostMessageW(b.window(), WM_HOTKEY, static_cast<WPARAM>(kKeys * 16 + kRight), 0);  // no key of ours
        MSG message;
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
    };
    b.press(kLeft);  // returns when all of it is done
    CHECK(world->take() == Log{"down Esc", "up Esc", "open C:\\x"});
}

TEST(Hands_do_not_wait_for_ever_for_something_stuck) {
    const auto world = std::make_shared<Pumping>();
    const auto down = std::make_shared<std::atomic<bool>>(false);
    const auto grabbed = std::make_shared<std::atomic<int>>(0);
    Hands hands(world, [=](HWND) {
        auto made = std::make_unique<Bench::Pretended>();
        made->down = down;
        made->grabbed = grabbed;
        return made;
    });
    Keys keys = chosen();
    keys.left = {"open", "C:\\x", ""};
    hands.set(keys, kAll);
    REQUIRE(soon([&] { return *grabbed == 5; }));
    world->inside = [] { Sleep(3000); };
    PostMessageW(Bench::window(), WM_HOTKEY, static_cast<WPARAM>(kLeft), 0);
    Sleep(100);
    const ULONGLONG from = GetTickCount64();
    hands.stop();
    CHECK(GetTickCount64() - from < 2000);
    CHECK(soon([&] { return *grabbed == 0; }));  // and it lets go as soon as it can
}

TEST(Hands_know_how_long_a_press_lay_waiting) {
    struct Counting : Pumping {
        std::atomic<int> ups = 0;
        bool up(const tl::Chord &chord) override {
            const bool done = Pumping::up(chord);
            ++ups;
            return done;
        }
    };
    const auto world = std::make_shared<Counting>();
    Bench b;
    b.hands.stop();
    Hands hands(world, [&](HWND) {
        auto made = std::make_unique<Bench::Pretended>();
        made->down = b.down;
        made->grabbed = b.grabbed;
        return made;
    });
    world->inFront = at::claude;
    Keys keys = chosen();
    keys.left = {"open", "C:\\x", ""};
    keys.middle.action = "ai-accept";
    hands.set(keys, kAll);
    REQUIRE(soon([&] { return *b.grabbed == 5; }));
    const auto opened = std::make_shared<std::atomic<bool>>(false);
    world->inside = [opened] {  // and it looks at no message meanwhile
        while (!*opened) Sleep(10);
    };
    PostMessageW(Bench::window(), WM_HOTKEY, static_cast<WPARAM>(kLeft), 0);
    PostMessageW(Bench::window(), WM_HOTKEY, static_cast<WPARAM>(kMiddle), 0);  // Accept
    PostMessageW(Bench::window(), WM_HOTKEY, static_cast<WPARAM>(kRight), 0);   // Stop, which is never too late
    Sleep(700);  // however slow this PC is, Accept has now waited longer than half a second
    *opened = true;
    REQUIRE(soon([&] { return world->ups == 1; }));  // Stop's Esc, the last of them
    Bench::press(kPress);                            // which does nothing, but waits for the thread
    CHECK(world->take() == Log{"open C:\\x",
                               "tell That press of Accept reached Tapalight more than half a second late, so it "
                               "pressed nothing. Press it again if you still mean it.",
                               "down Esc", "up Esc"});
    world->inside = [] {};
    Sleep(600);
    Bench::press(kMiddle);  // one that another thread sent never lay waiting, however old the last one is
    CHECK(world->take() == tapped("Enter"));
}

namespace {

// The left key opens the list, and three chats wait: c began last. The dial scrolls.
struct Choosing {
    ClaudeHearsPrograms with;
    Pumping world;
    Hotkeys hotkeys;
    Bindings bindings{world, hotkeys};
    Keys keys = chosen();

    explicit Choosing(const char *press = "ai-attention") {
        world.inFront = at::claude;
        world.all = {chat("a", 10), chat("b", 20), chat("c", 30)};
        keys.left.action = "ai-choose";
        keys.press.action = press;
        bindings.set(keys, kAll);
    }
    static SessionInfo chat(const char *id, double since) {
        return {.tool = "codex", .session = id, .status = Status::Attention, .seen = since, .since = since,
                .asked = since};
    }
    void open(double now = 100) {
        bindings.pressed(kLeft, now);
        CHECK(world.take() == Log{"list c b a > c"});
        CHECK(bindings.choosing());
    }
    void holdDial(double now) {
        hotkeys.down.insert(kPress);
        bindings.pressed(kPress, now);
        CHECK(bindings.busy());
        bindings.tick(now + 0.6);
        hotkeys.down.erase(kPress);
        bindings.tick(now + 0.7);
        CHECK(!bindings.busy());
    }
};

}  // namespace

TEST(The_dial_moves_the_choice_and_does_not_scroll) {
    Choosing d;
    d.open();
    d.bindings.pressed(kTurnRight, 101);
    d.bindings.pressed(kTurnRight, 101);
    d.bindings.pressed(kTurnLeft, 101);
    CHECK(d.world.take() == Log{"list c b a > b", "list c b a > a", "list c b a > b"});
    d.bindings.releaseAll();
    CHECK(d.world.take() == Log{"list closed"});
    d.bindings.pressed(kTurnRight, 102);
    CHECK(d.world.take() == Log{"wheel -3"});
}

TEST(The_same_key_or_the_dials_press_goes_to_the_chosen_chat) {
    for (const char *press : {"ai-attention", "media-mute", "ai-dictate", "none"})
        for (const int key : {kLeft, kPress}) {
            Choosing d(press);
            d.open();
            d.bindings.pressed(kTurnRight, 101);
            d.world.take();
            d.bindings.pressed(key, 102);
            CHECK(d.world.take() == Log{"list closed", "link codex://threads/b"});
            CHECK(!d.bindings.choosing());
            CHECK(!d.bindings.busy());
        }
}

TEST(A_short_dial_press_opens_on_release_and_a_hold_offers_actions_without_opening) {
    for (bool hold : {false, true}) {
        Choosing d("ai-choose");
        d.open();
        d.hotkeys.down.insert(kPress);
        d.bindings.pressed(kPress, 101);
        d.bindings.tick(101.4);
        CHECK(d.bindings.busy() && d.world.take().empty());
        if (hold) {
            d.bindings.tick(101.6);
            CHECK(d.world.take() == Log{"options 2 > 0"});
            d.bindings.pressed(kPress, 101.7);  // repeat
        }
        d.hotkeys.down.erase(kPress);
        d.bindings.tick(hold ? 101.8 : 101.5);
        CHECK(!d.bindings.busy());
        if (hold) {
            CHECK(d.world.take().empty() && d.bindings.choosing());
            d.bindings.pressed(kTurnRight, 102);
            d.bindings.pressed(kPress, 103);
            CHECK(d.world.take() == Log{"options 2 > 1", "list c b a > c"});
        } else CHECK(d.world.take() == Log{"list closed", "link codex://threads/c"});
    }
}

TEST(Stop_interrupts_a_dial_hold_before_or_after_the_actions_appear) {
    for (double duration : {0.2, 0.8}) {
        Choosing d;
        d.open();
        d.hotkeys.down.insert(kPress);
        d.bindings.pressed(kPress, 101);
        d.bindings.tick(101 + duration);
        d.world.take();
        d.bindings.pressed(kRight, 102);
        d.hotkeys.down.erase(kPress);
        d.bindings.tick(103);
        CHECK(d.world.take() == Log{"list closed", "down Esc", "up Esc"});
        CHECK(!d.bindings.busy() && !d.bindings.choosing() && !d.world.managed);
    }
}

TEST(A_dial_action_stays_with_the_request_shown_when_another_appears) {
    Choosing d;
    d.bindings.set(findLayout("multi")->keys, kAll);
    auto &chat = d.world.all.back();
    chat.requests = {{30, 42, false, "Bash", 30}};
    chat.slot = ChatSlot::A;
    chat.pinned = true;
    d.bindings.pressed(kPress, 100);
    d.holdDial(101);
    CHECK(d.world.take() == Log{"list c b a > c", "options 7 > 0"});
    chat.requests.insert(chat.requests.begin(), Request{102, 43, false, "Edit", 102});
    d.bindings.tick(102);
    for (int i = 0; i < 5; i++) d.bindings.pressed(kTurnRight, 103);
    d.bindings.pressed(kPress, 104);
    REQUIRE(d.world.managed);
    CHECK(d.world.managed->command == PickerCommand::Remind);
    CHECK(d.world.managed->request.serial == 42 && d.world.managed->reminder == Reminder::FifteenMinutes);
    CHECK(!d.bindings.choosing());
}

TEST(A_stale_request_or_finished_result_cannot_be_changed_by_the_dial) {
    for (bool finished : {false, true}) {
        Choosing d("ai-choose");
        d.world.all = {Choosing::chat("c", 30)};
        auto &only = d.world.all.front();
        if (finished) {
            only.status = Status::Done;
            only.completion = 17;
        } else only.requests = {{30, 17}};
        d.bindings.pressed(kPress, 100);
        d.holdDial(101);
        d.bindings.pressed(kTurnRight, 102);
        d.world.take();
        if (finished) only.completion = 18;
        else {
            only.muted = {{500, 17}};
            only.requests = {{102, 18}};
        }
        d.bindings.pressed(kPress, 103);
        CHECK(!d.world.managed && !d.bindings.choosing());
        CHECK(d.world.take() == Log{"list closed", "tell That action changed. Open the list again to see the current choices."});
    }
}

TEST(Switching_layouts_needs_no_chat_and_guards_Accept_even_on_the_new_keys) {
    Choosing d;
    d.world.all.clear();
    d.keys.middle.action = "switch-layout";
    d.keys.left.action = "ai-accept";
    d.bindings.set(d.keys, kAll);
    d.bindings.pressed(kMiddle, 100);
    d.bindings.pressed(kTurnRight, 101);
    CHECK(d.world.take() == Log{"options 2 > 0", "options 2 > 1"});
    d.bindings.pressed(kLeft, 102);
    CHECK(d.world.layout.empty() && d.bindings.choosing());
    CHECK(d.world.take() == Log{"tell Accept pressed nothing. Press the key that opened the list to choose."});
    d.bindings.pressed(kPress, 103);
    CHECK(d.world.layout == L"Second" && d.world.take() == Log{"list closed"});
    d.bindings.set(findLayout("vibe")->keys, kAll);
    d.bindings.pressed(kLeft, 103.5);
    CHECK(d.world.take() == Log{"tell Accept pressed nothing. Check the chat before pressing Accept again."});
    d.bindings.pressed(kLeft, 104.1);
    CHECK(d.world.take() == tapped("Enter"));
}

TEST(A_tray_layout_change_guards_Accept_from_the_moment_it_closes_the_chat_list) {
    Recorder world;
    world.inFront = at::claude;
    world.all = {Choosing::chat("one", 1)};
    Hotkeys hotkeys;
    Bindings bindings{world, hotkeys, [] { return 102.0; }};
    bindings.set(findLayout("multi")->keys, kAll);
    bindings.pressed(kPress, 100);
    CHECK(bindings.choosing());
    bindings.releaseAll();  // the tray releases the controls before applying the new layout
    bindings.set(findLayout("vibe")->keys, kAll);
    CHECK(!bindings.choosing());
    world.take();
    bindings.pressed(kLeft, 102.25);
    CHECK(world.take() == Log{"tell Accept pressed nothing. Check the chat before pressing Accept again."});
    bindings.pressed(kLeft, 103.1, 0.2);  // queued during the guard
    CHECK(world.take().empty());
    bindings.pressed(kLeft, 103.1);
    CHECK(world.take() == tapped("Enter"));
}

TEST(A_chat_link_change_needs_a_fresh_choice_even_after_a_refresh_or_a_dial_hold) {
    for (int mode = 0; mode < 3; ++mode) {
        Choosing d;
        d.bindings.set(findLayout("multi")->keys, kAll);
        d.world.all = {{.tool = "claude", .session = "same", .status = Status::Running, .seen = 1, .host = "local_old"}};
        d.bindings.pressed(kPress, 100);
        REQUIRE(d.bindings.choosing());
        d.world.all.front().host = "local_new";
        if (mode == 1) d.bindings.tick(100.25);
        if (mode == 2) d.holdDial(100.25);
        d.world.take();
        d.bindings.pressed(kPress, 101);
        CHECK(!d.bindings.choosing());
        CHECK(d.world.take() == Log{"list closed", "tell That chat changed. Open the list again to see the current chats."});
        d.bindings.pressed(kPress, 103);
        REQUIRE(d.bindings.choosing());
        d.world.take();
        d.bindings.pressed(kPress, 103.25);
        CHECK(d.world.take() == Log{"list closed", "link claude://code/continue?session=local_new"});
    }
}

TEST(Two_quick_presses_go_to_the_newest_wait) {
    Choosing d;
    d.open();
    d.bindings.pressed(kLeft, 100.2);
    CHECK(d.world.take() == Log{"list closed", "link codex://threads/c"});
}

TEST(Stop_closes_the_list_and_acts) {
    Choosing d("ai-stop");
    for (const int key : {kRight, kPress}) {
        d.open();
        d.bindings.pressed(key, 101);
        CHECK(d.world.take() == Log{"list closed", "down Esc", "up Esc"});
        CHECK(!d.bindings.choosing());
    }
}

TEST(A_separate_Accept_leaves_the_list_and_its_choice_alone) {
    Choosing d;
    d.keys.right.action = "ai-accept";
    d.bindings.set(d.keys, kAll);
    d.open();
    d.bindings.pressed(kRight, 101);
    CHECK(d.world.take() == Log{"tell Accept pressed nothing. Press the key that opened the list to go to the selected chat."});
    CHECK(d.bindings.choosing());
    d.bindings.pressed(kLeft, 101.1);
    CHECK(d.world.take() == Log{"list closed", "link codex://threads/c"});
    d.bindings.pressed(kRight, 101.5);
    CHECK(d.world.take() == Log{"tell Accept pressed nothing. Check the chat before pressing Accept again."});
    d.bindings.pressed(kRight, 102.2, 0.2);  // made before the end of the guard
    CHECK(d.world.take().empty());
    d.bindings.pressed(kRight, 102.2);
    CHECK(d.world.take() == tapped("Enter"));
}

TEST(Review_keeps_Stop_immediate_and_guards_Accept_from_the_end_of_a_slow_opening) {
    for (bool several : {false, true}) {
        Pumping world;
        world.inFront = at::claude;
        Hotkeys hotkeys;
        Bindings bindings(world, hotkeys, [] { return 110.0; });  // opening took ten seconds
        bindings.set(findLayout("review")->keys, kAll);
        world.all = {Choosing::chat("a", 1)};
        if (several) {
            world.all.push_back(Choosing::chat("b", 2));
            bindings.pressed(kPress, 99);
            bindings.pressed(kTurnRight, 99.1);
            CHECK(world.take() == Log{"list b a > b", "list b a > a"});
        }
        world.inside = [&] {
            bindings.pressedMeanwhile(kLeft, 105);
            bindings.pressedMeanwhile(kRight, 106);
        };
        bindings.pressed(kPress, 100);
        Log expected{"down Esc", "up Esc", "link codex://threads/a"};
        if (several) expected.insert(expected.begin(), "list closed");
        CHECK(world.take() == expected);
        bindings.pressed(kLeft, 110.1, 0.2);
        CHECK(world.take() == Log{"tell Accept pressed nothing. Check the chat before pressing Accept again."});
        bindings.pressed(kRight, 110.2);
        CHECK(world.take() == tapped("Esc"));
        bindings.pressed(kLeft, 111.1, 0.2);
        CHECK(world.take().empty());
        bindings.pressed(kLeft, 111.1);
        CHECK(world.take() == tapped("Enter"));
    }
}

TEST(A_separate_Accept_just_after_the_picker_expires_cannot_answer_the_window_behind_it) {
    Choosing d;
    d.bindings.set(findLayout("review")->keys, kAll);
    d.bindings.pressed(kPress, 100);
    d.bindings.tick(104);
    CHECK(d.world.take() == Log{"list c b a > c", "list closed"});
    d.bindings.pressed(kLeft, 104.2);
    CHECK(d.world.take() == Log{"tell Accept pressed nothing. Check the chat before pressing Accept again."});
    d.bindings.pressed(kLeft, 105.1);
    CHECK(d.world.take() == tapped("Enter"));
}

TEST(Stop_acts_while_the_chosen_chat_is_being_opened) {
    Choosing d;
    d.open();
    d.world.inside = [&] { d.bindings.pressedMeanwhile(kRight, 101); };
    d.bindings.pressed(kLeft, 101);
    CHECK(d.world.take() == Log{"list closed", "down Esc", "up Esc", "link codex://threads/c"});
}

TEST(Lending_the_dial_its_key_does_not_close_the_list) {
    Choosing d;
    d.bindings.set(d.keys, 0b111);
    d.open();
    d.bindings.set(d.keys, kAll);
    d.bindings.pressed(kTurnRight, 101);
    CHECK(d.world.take() == Log{"list c b a > b"});
}

TEST(Dictation_begun_from_the_open_list_goes_on_when_the_dial_gets_its_key_back) {
    Choosing d;
    d.open();
    d.hotkeys.down.insert(kMiddle);
    d.bindings.pressed(kMiddle, 101);
    CHECK(d.world.take() == Log{"list closed", "down RightCtrl"});
    d.bindings.set(d.keys, 0b111);
    d.bindings.tick(101.1);
    CHECK(d.world.take().empty());
    CHECK(d.bindings.busy());
    d.hotkeys.down.clear();
    d.bindings.tick(102);
    CHECK(d.world.take() == Log{"up RightCtrl"});
}

TEST(The_list_goes_by_itself_and_when_the_keys_change) {
    const std::function<void(Choosing &)> ways[] = {
        [](Choosing &d) { d.bindings.tick(104); },
        [](Choosing &d) { d.bindings.releaseAll(); },
        [](Choosing &d) { d.bindings.setObserver([](int) {}); },
        [](Choosing &d) { d.bindings.set(chosen(), kAll); },
        [](Choosing &d) {  // the chosen one ends
            d.world.all.pop_back();
            d.bindings.tick(101);
        },
    };
    for (const auto &way : ways) {
        Choosing d;
        d.open();
        way(d);
        CHECK(d.world.take() == Log{"list closed"});
        CHECK(!d.bindings.choosing());
        d.bindings.tick(200);
        CHECK(d.world.take().empty());
    }
}

TEST(The_open_list_follows_the_chats) {
    Choosing d;
    d.open();
    d.world.all.erase(d.world.all.begin());
    d.world.all.push_back(Choosing::chat("d", 101));
    d.bindings.tick(102);
    CHECK(d.world.take() == Log{"list c b d > c"});
}

TEST(Waiting_review_never_retargets_a_press_when_the_highlighted_chat_is_answered) {
    for (bool refreshed : {false, true}) {
        Choosing d("ai-review-waiting");
        d.world.all[0].status = Status::Running;
        d.bindings.pressed(kPress, 100);
        CHECK(d.world.take() == Log{"list c b > c"});
        d.world.all[2].status = Status::Running;
        if (refreshed) d.bindings.tick(100.1);
        d.bindings.pressed(kPress, 100.2);
        CHECK(!d.bindings.choosing());
        const auto result = d.world.take();
        REQUIRE(result.size() == 2);
        CHECK(result[0] == "list closed" && result[1].starts_with("tell "));
        d.bindings.tick(101.3);
        d.bindings.pressed(kPress, 101.4);
        CHECK(d.world.take() == Log{"link codex://threads/b"});
    }
}

TEST(It_says_so_if_the_dial_cannot_move_the_choice) {
    Choosing d;
    d.keys.turn.action = "own";
    d.bindings.set(d.keys, kAll);
    d.bindings.pressed(kLeft, 100);
    CHECK(d.world.take() == Log{"list c b a > c",
                                "tell To move in this list, give the dial's turn an action in Tapalight's settings."});
    d.bindings.pressed(kLeft, 101);
    CHECK(d.world.take() == Log{"list closed", "link codex://threads/c"});
}

TEST(With_no_chat_the_key_that_chooses_says_why) {
    Choosing d;
    d.world.all.clear();
    d.bindings.pressed(kLeft, 100);
    CHECK(d.world.take() ==
          Log{"tell Tapalight has heard of no AI chat that is running, waiting for you or just finished."});
    CHECK(!d.bindings.choosing());
}

TEST(With_no_chat_a_quick_press_of_the_dial_does_nothing) {
    Choosing d("ai-accept");
    d.world.all.clear();
    d.bindings.pressed(kLeft, 100);
    d.world.take();
    d.bindings.pressed(kPress, 100.4);  // it has just been said why
    CHECK(d.world.take().empty());
    d.bindings.pressed(kTurnRight, 100.5);
    CHECK(d.world.take() == Log{"wheel -3"});
    CHECK(!d.bindings.showing());
    d.bindings.pressed(kPress, 101.1);
    CHECK(d.world.take() == tapped("Enter"));
}

TEST(Hands_end_the_list_by_themselves) {
    Bench b;
    b.world->all = {Choosing::chat("a", 1)};
    Keys keys = chosen();
    keys.left.action = "ai-choose";
    b.hands.set(keys, kAll);
    REQUIRE(soon([&] { return *b.grabbed == 5; }));
    b.press(kLeft);
    CHECK(b.world->take() == Log{"list a > a"});
    Sleep(4600);
    b.press(kPress);  // which does nothing, but waits for the thread
    CHECK(b.world->take() == Log{"list closed"});
}

TEST(A_press_of_the_dial_just_after_the_list_went_by_itself_does_nothing) {
    const std::function<void(Choosing &)> ways[] = {
        [](Choosing &d) { d.bindings.tick(104); },
        [](Choosing &d) {  // the chosen chat ends
            d.world.all.pop_back();
            d.bindings.tick(104);
        },
    };
    for (const auto &way : ways) {
        Choosing d("ai-accept");
        d.open();
        way(d);
        CHECK(d.world.take() == Log{"list closed"});
        CHECK(d.world.dialLent);  // or a press would still be Enter, if that is what the keypad sends for it
        d.bindings.pressed(kPress, 104.3);
        CHECK(d.world.take() == Log{"tell The list had just closed, so that press did nothing."});
        d.bindings.pressed(kPress, 104.9);  // nor does a second one
        CHECK(d.world.take().empty());
        CHECK(d.world.dialLent);
        d.bindings.tick(105);  // the presses did not make it longer
        CHECK(!d.world.dialLent);
        d.bindings.pressed(kPress, 105.1);
        CHECK(d.world.take() == tapped("Enter"));
    }
}

TEST(A_press_of_the_dial_that_comes_twice_only_chooses) {
    Choosing d("ai-accept");
    d.open();
    d.bindings.pressed(kPress, 101);
    CHECK(d.world.take() == Log{"list closed", "link codex://threads/c"});
    CHECK(d.world.dialLent);  // or the second would be Enter, if that is what the keypad sends for it
    d.bindings.pressed(kPress, 101.3);
    CHECK(d.world.take() == Log{"tell The list had just closed, so that press did nothing."});
    d.bindings.tick(101.4);  // the first since the chat was opened
    d.bindings.tick(102.3);
    CHECK(d.world.dialLent);
    d.bindings.tick(102.4);
    CHECK(!d.world.dialLent);
    CHECK(!d.bindings.showing());
    d.bindings.pressed(kPress, 102.5);
    CHECK(d.world.take() == tapped("Enter"));
}

TEST(A_second_press_made_while_the_chat_was_being_opened_does_nothing) {
    Choosing d("copy");
    d.open();
    d.bindings.pressed(kPress, 101);
    d.world.take();
    d.bindings.pressed(kPress, 104, 1.7);  // it took three seconds
    CHECK(d.world.take() == Log{"tell The list had just closed, so that press did nothing."});
    d.bindings.tick(104.2);
    d.bindings.pressed(kPress, 105.3, 0.2);  // one counts from when it was made
    CHECK(d.world.take().empty());
    d.bindings.pressed(kPress, 105.3);
    CHECK(d.world.take() == tapped("Ctrl+C"));
}

TEST(Hands_do_nothing_for_a_second_press_however_long_the_chat_took_to_open) {
    const auto world = std::make_shared<Pumping>();
    Bench b;
    b.hands.stop();
    Hands hands(world, [&](HWND) {
        auto made = std::make_unique<Bench::Pretended>();
        made->down = b.down;
        made->grabbed = b.grabbed;
        return made;
    });
    world->inFront = at::claude;
    world->all = {Choosing::chat("a", 1)};
    Keys keys = chosen();
    keys.left.action = "ai-choose";
    keys.middle.action = "none";
    keys.right = {"open", "C:\\x", ""};
    keys.press.action = "ai-accept";
    hands.set(keys, kAll);
    REQUIRE(soon([&] { return *b.grabbed == kKeys; }));
    const auto opened = std::make_shared<std::atomic<bool>>(false);
    const auto openings = std::make_shared<std::atomic<int>>(0);
    world->inside = [opened, openings] {  // and it looks at no message meanwhile
        ++*openings;
        while (!*opened) Sleep(10);
    };
    Bench::press(kLeft);
    PostMessageW(Bench::window(), WM_HOTKEY, static_cast<WPARAM>(kPress), 0);
    Sleep(1200);
    PostMessageW(Bench::window(), WM_HOTKEY, static_cast<WPARAM>(kPress), 0);
    PostMessageW(Bench::window(), WM_HOTKEY, static_cast<WPARAM>(kRight), 0);
    *opened = true;
    REQUIRE(soon([&] { return *openings == 2; }));
    Bench::press(kMiddle);  // which does nothing, but waits for the thread
    CHECK(world->take() == Log{"list a > a", "list closed", "link codex://threads/a",
                               "tell The list had just closed, so that press did nothing.", "open C:\\x"});
}

TEST(After_a_choice_the_dial_turns_as_usual_and_Stop_acts) {
    Choosing d("ai-accept");
    d.open();
    d.bindings.pressed(kPress, 101);
    d.world.take();
    d.bindings.pressed(kTurnRight, 101.2);
    CHECK(d.world.take() == Log{"wheel -3"});
    d.bindings.pressed(kPress, 101.4);
    CHECK(d.world.take() == Log{"tell The list had just closed, so that press did nothing."});
    d.bindings.pressed(kRight, 101.5);
    CHECK(d.world.take() == tapped("Esc"));
    d.bindings.pressed(kPress, 101.6);  // another key does not end it, and why has just been said
    CHECK(d.world.take().empty());
    CHECK(d.world.dialLent);
}

TEST(The_dial_is_its_own_again_a_moment_after_the_list_went) {
    Choosing d("ai-accept");
    d.open();
    d.bindings.tick(104);
    d.world.take();
    d.bindings.tick(104.5);
    CHECK(d.world.dialLent);
    CHECK(d.bindings.showing());
    d.bindings.tick(105);
    CHECK(!d.world.dialLent);
    CHECK(!d.bindings.showing());
    d.bindings.pressed(kPress, 105.1);
    CHECK(d.world.take() == tapped("Enter"));
}

TEST(Other_keys_act_at_once_after_the_list_went) {
    Choosing d("ai-stop");
    for (const int key : {kRight, kPress}) {
        d.open();
        d.bindings.tick(104);
        d.world.take();
        d.bindings.pressed(key, 104.1);
        CHECK(d.world.take() == tapped("Esc"));
        d.bindings.tick(105);
        CHECK(!d.world.dialLent);
    }
    d.open();
    d.bindings.tick(104);
    d.world.take();
    d.bindings.pressed(kLeft, 104.1);
    CHECK(d.world.take() == Log{"list c b a > c"});
}

TEST(A_list_that_could_not_be_taken_away_is_tried_again_and_Stop_acts) {
    struct Stuck : Pumping {
        int fails = 0;
        void showPicker(const std::optional<PickerView> &view) override {
            if (!view && fails && fails--) throw std::bad_alloc();
            Pumping::showPicker(view);
        }
    } world;
    ClaudeHearsPrograms with;
    Hotkeys hotkeys;
    Bindings bindings{world, hotkeys};
    world.inFront = at::claude;
    world.all = {Choosing::chat("c", 1)};
    Keys keys = chosen();
    keys.left.action = "ai-choose";
    bindings.set(keys, kAll);
    bindings.pressed(kLeft, 100);
    world.take();
    world.fails = 1;
    bindings.pressed(kRight, 101);
    CHECK(world.take() == tapped("Esc"));
    CHECK(bindings.showing());
    bindings.tick(101.3);
    CHECK(world.take() == Log{"list closed"});
    CHECK(!bindings.showing());
}

TEST(A_turn_of_the_dial_just_after_the_list_went_is_still_meant_for_it) {
    Choosing d("ai-accept");
    d.open();
    d.bindings.tick(104);
    d.world.take();
    for (const double now : {104.4, 105.2}) {  // the second is more than a second after the list went
        d.bindings.pressed(kTurnRight, now);
        for (const std::string &done : d.world.take())
            CHECK(done == "tell The list had just closed, so that turn did nothing.");
        CHECK(d.world.dialLent);
    }
    d.bindings.tick(105.5);
    CHECK(d.world.dialLent);
    d.bindings.pressed(kPress, 106.1);
    CHECK(d.world.take() == Log{"tell The list had just closed, so that press did nothing."});
    d.bindings.tick(106.2);
    CHECK(!d.world.dialLent);
}
