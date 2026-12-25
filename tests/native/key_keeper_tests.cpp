// Lending keys over a connection that may be stale or absent.
#include <algorithm>
#include <memory>
#include <vector>

#include "check.h"
#include "core/key_keeper.h"
#include "temp.h"

using namespace tl;

namespace {

struct Pad : SimulatedPort {
    int refuses = -1, times = 1;  // a key that is not written, that many times
    void writeKey(int key, const Record &record, const Record &original,
                  const std::optional<KeypadKey> &lent) override {
        if (key == refuses && times-- > 0) throw PortError("stale handle");
        SimulatedPort::writeKey(key, record, original, lent);
    }
};

struct Shared : LedPort {
    std::shared_ptr<Pad> pad;
    explicit Shared(std::shared_ptr<Pad> p) : pad(std::move(p)) {}
    Record read(int led) override { return pad->read(led); }
    void write(int led, const Record &record, const Record &original) override { pad->write(led, record, original); }
    Record readKey(int key) override { return pad->readKey(key); }
    void writeKey(int key, const Record &record, const Record &original,
                  const std::optional<KeypadKey> &lent) override {
        pad->writeKey(key, record, original, lent);
    }
};

struct Shown : Keyboard {
    std::vector<KeypadKey> held, letGone, given_;
    int deaf = 0;  // how often it does not take a release, as in front of a program running as administrator
    bool down(const KeypadKey &key) override { return !deaf && std::ranges::find(held, key) != held.end(); }
    bool letGo(const KeypadKey &key) override {
        if (deaf) return !deaf--;
        if (std::erase(held, key)) letGone.push_back(key);
        return true;
    }
    void given(const KeypadKey &key) override { given_.push_back(key); }
};

KeyWish neutralWish(int key) { return {{neutralKey(key)}, neutralKey(key), false}; }

struct Setup {
    TempDir dir;
    std::shared_ptr<Shown> keyboard = std::make_shared<Shown>();
    std::shared_ptr<Pad> pad = std::make_shared<Pad>();
    int connects = 0;
    bool absent = false, busy = false;
    KeyKeeper keeper{dir.path, [this]() -> std::unique_ptr<LedPort> {
                         ++connects;
                         if (absent) throw Absent("No FiiO KB1 found.");
                         if (busy) throw PortError("The keypad did not answer.");
                         return std::make_unique<Shared>(pad);
                     }, keyboard};
    KeyWishes one{};
    Setup() { one[2] = neutralWish(2); }
};

}  // namespace

TEST(KeyKeeper_opens_nothing_without_need) {
    Setup s;
    CHECK(s.keeper.keep({}));
    CHECK(s.connects == 0);
    CHECK(s.keeper.taken() == 0);
}

TEST(KeyKeeper_keeps_its_connection_and_replaces_a_stale_one) {
    Setup s;
    CHECK(s.keeper.keep(s.one));
    CHECK(s.keeper.keep(s.one));
    CHECK(s.connects == 1);
    s.pad->failOnce = true;
    CHECK(s.keeper.keep(s.one));
    CHECK(s.connects == 2);
    CHECK(s.keeper.taken() == 1u << 2);
    CHECK(!s.keeper.problem());
}

TEST(KeyKeeper_says_why_it_failed_and_recovers) {
    Setup s;
    const auto own = s.pad->keys;
    CHECK(s.keeper.keep(s.one));
    s.absent = true;
    s.pad->failOnce = true;
    CHECK(!s.keeper.keep({}));
    CHECK(s.keeper.taken() == 0);
    CHECK(s.keeper.problem() == "No FiiO KB1 found.");
    s.absent = false;
    CHECK(s.keeper.keep({}));
    CHECK(!s.keeper.problem());
    CHECK(s.pad->keys == own);
    const int before = s.connects;
    CHECK(s.keeper.keep({}));  // nothing is owed now
    CHECK(s.connects == before);
}

TEST(KeyKeeper_reports_a_damaged_file) {
    Setup s;
    s.pad->keys[2] = neutral(2, s.pad->keys[2]);
    put(s.dir.path / L"keys.json", "{");
    CHECK(!s.keeper.keep({}));
    CHECK(s.keeper.problem().value_or("").find("damaged") != std::string::npos);
}

TEST(KeyKeeper_forgets_what_it_said_once_nothing_is_wished) {
    Setup s;
    KeyWishes media{};
    media[2].keys = {media[2].now = {kMediaMode, 14}};  // which the left key sends by itself
    media[0] = neutralWish(0);
    CHECK(s.keeper.keep(media));
    s.pad->keys[2][20] = 0x55;
    media[0] = {};
    CHECK(s.keeper.keep(media));
    CHECK(s.keeper.problem());
    CHECK(s.keeper.keep({}));
    CHECK(!s.keeper.problem());
}

TEST(KeyKeeper_says_which_key_another_program_has_changed) {
    Setup s;
    KeyWishes two = s.one;
    two[0] = neutralWish(0);
    CHECK(s.keeper.keep(two));
    s.pad->keys[2][20] = 0x55;
    s.pad->keys[2][16] = 0x03;
    CHECK(s.keeper.keep(two));
    CHECK(s.keeper.taken() == 1u);
    CHECK(s.keeper.problem().value_or("").find("left key") != std::string::npos);
    CHECK(s.keeper.keep({}));
    CHECK(!s.keeper.problem());
}

// Lent keys that are down.

namespace {

constexpr KeypadKey kRightCtrl{kKeyboardMode, 0x10};

struct Dictating : Setup {
    KeyWishes elsewhere{}, inFront{};  // the app that hears only a real key
    Dictating() {
        elsewhere[1] = inFront[1] = {{neutralKey(1), kRightCtrl}, neutralKey(1), false};
        inFront[1].now = kRightCtrl;
        inFront[1].realOnly = true;
    }
};

}  // namespace

TEST(KeyKeeper_waits_for_a_key_that_is_down_but_not_for_ever) {
    Dictating s;
    s.keeper.keep(s.inFront);
    CHECK(!s.keeper.shouldWait(s.elsewhere, 10));
    s.keyboard->held = {kRightCtrl};
    CHECK(!s.keeper.shouldWait(s.inFront, 10));  // nothing would change
    CHECK(s.keeper.shouldWait(s.elsewhere, 10) && s.keeper.waiting());
    CHECK(s.keeper.shouldWait(s.elsewhere, 11.9));
    CHECK(!s.keeper.shouldWait(s.elsewhere, 12.1));
    s.keyboard->held.clear();
    s.keeper.keep(s.elsewhere);
    CHECK(!s.keeper.waiting());
    s.keyboard->held = {neutralKey(1)};
    CHECK(s.keeper.shouldWait(s.inFront, 20));
    s.keyboard->held.clear();
    CHECK(!s.keeper.shouldWait(s.inFront, 20.1) && !s.keeper.waiting());
    s.keyboard->held = {neutralKey(1)};
    CHECK(s.keeper.shouldWait(s.inFront, 30));  // counted anew
    CHECK(!s.keeper.shouldWait(s.elsewhere, 31) && !s.keeper.waiting());  // back again meanwhile
}

TEST(KeyKeeper_lets_go_once_of_a_lent_key_left_down) {
    Dictating s;
    s.keeper.keep(s.inFront);
    s.keeper.keep(s.elsewhere);
    CHECK(s.keyboard->letGone.empty());  // it was up
    s.keeper.keep(s.inFront);
    s.keyboard->held = {kRightCtrl};
    s.keeper.keep(s.inFront);
    CHECK(s.keyboard->letGone.empty());  // it may well be held
    s.keeper.keep(s.elsewhere);
    CHECK(s.keyboard->letGone == std::vector{kRightCtrl});
    s.keyboard->held = {kRightCtrl};  // the user's own keyboard
    s.keeper.keep(s.elsewhere);
    s.keeper.keep({});
    CHECK(s.keyboard->letGone.size() == 1);
}

TEST(KeyKeeper_lets_go_of_what_was_down_when_the_keypad_went) {
    Dictating s;
    s.keeper.keep(s.inFront);
    s.keyboard->held = {kRightCtrl};
    s.absent = s.pad->failOnce = true;
    CHECK(!s.keeper.keep(s.inFront));
    CHECK(s.keyboard->letGone == std::vector{kRightCtrl});
    s.keyboard->held = {kRightCtrl};
    CHECK(!s.keeper.shouldWait(s.elsewhere, 10));  // for a keypad that is not there
    CHECK(!s.keeper.keep(s.inFront));
    CHECK(s.keyboard->letGone.size() == 1);
}

TEST(KeyKeeper_lets_go_again_until_Windows_takes_it) {
    for (const bool unplugged : {false, true}) {
        Dictating s;
        s.keeper.keep(s.inFront);
        s.keyboard->held = {kRightCtrl};
        s.keyboard->deaf = 3;
        s.absent = s.pad->failOnce = unplugged;
        CHECK(s.keeper.keep(s.elsewhere) == !unplugged);
        s.keeper.keep(s.elsewhere);
        CHECK(s.keyboard->letGone.empty());
        for (int i = 0; i < 3; i++) s.keeper.letGoOwed();
        CHECK(s.keyboard->letGone == std::vector{kRightCtrl});
        s.keyboard->held = {kRightCtrl};
        s.keeper.letGoOwed();
        CHECK(s.keyboard->letGone.size() == 1);
    }
    Dictating s;
    s.keeper.keep(s.inFront);
    s.keyboard->held = {kRightCtrl};
    s.keyboard->deaf = 3;
    s.keeper.keep({});
    s.keeper.finish();
    CHECK(s.keyboard->letGone == std::vector{kRightCtrl});
}

// It may well be held there, and be let go of there.
TEST(KeyKeeper_does_not_take_a_keypad_that_fails_for_one_that_is_gone) {
    const auto failing = [](Dictating &s) {
        s.keeper.keep(s.inFront);
        s.busy = s.pad->failOnce = true;
        CHECK(!s.keeper.keep(s.inFront));
        s.keyboard->held = {kRightCtrl};
        CHECK(!s.keeper.keep(s.inFront));
        CHECK(s.keyboard->letGone.empty());
        CHECK(s.keeper.shouldWait(s.elsewhere, 10));
    };
    Dictating unplugged;
    failing(unplugged);
    unplugged.absent = true;
    CHECK(!unplugged.keeper.keep(unplugged.inFront));
    CHECK(unplugged.keyboard->letGone == std::vector{kRightCtrl});

    Dictating recovered;
    failing(recovered);
    recovered.busy = false;
    CHECK(recovered.keeper.keep({}));
    CHECK(recovered.keyboard->letGone == std::vector{kRightCtrl});

    Dictating ended;  // while it still fails
    failing(ended);
    CHECK(!ended.keeper.keep({}));
    ended.keeper.finish();
    CHECK(ended.keyboard->letGone == std::vector{kRightCtrl});
}

TEST(KeyKeeper_lets_go_of_a_key_that_two_controls_gave_back_in_two_tries) {
    for (const int times : {1, 2}) {
        Dictating s;
        s.elsewhere[2] = neutralWish(2);
        s.elsewhere[2].keys.push_back(kRightCtrl);
        s.inFront[2] = s.elsewhere[2];
        s.inFront[2].now = kRightCtrl;
        s.keeper.keep(s.inFront);
        s.keyboard->held = {kRightCtrl};
        s.pad->refuses = 2;  // the middle key has been written by then
        s.pad->times = times;
        CHECK(s.keeper.keep(s.elsewhere) == (times == 1));
        CHECK(s.keyboard->letGone.empty() == (times == 2));  // the left key may still hold it
        CHECK(s.keeper.keep(s.elsewhere));
        CHECK(s.keyboard->letGone == std::vector{kRightCtrl});
    }
}

TEST(KeyKeeper_says_what_is_given_when_it_is) {
    Dictating s;
    s.keeper.keep(s.elsewhere);
    s.keeper.keep(s.elsewhere);
    CHECK(s.keyboard->given_ == std::vector{neutralKey(1)});
    s.keeper.keep(s.inFront);
    CHECK((s.keyboard->given_ == std::vector{neutralKey(1), kRightCtrl}));
}

TEST(KeyKeeper_leaves_a_key_that_another_control_still_has) {
    Dictating s;
    s.inFront[2] = s.inFront[1];
    s.inFront[2].keys[0] = neutralKey(2);
    s.keeper.keep(s.inFront);
    s.keyboard->held = {kRightCtrl};
    KeyWishes one = s.inFront;
    one[2] = {};
    s.keeper.keep(one);
    CHECK(s.keyboard->letGone.empty());
}

TEST(KeyKeeper_looks_at_everything_after_connecting_anew) {
    Dictating s;
    s.keeper.keep(s.elsewhere);
    s.pad->keys = SimulatedPort{}.keys;  // unplugged and back, before anyone noticed
    s.elsewhere[0] = neutralWish(0);
    s.pad->failOnce = true;
    CHECK(s.keeper.keep(s.elsewhere, false));
    CHECK(sends(s.pad->keys[1], neutralKey(1)));
}

TEST(KeyKeeper_tells_of_keys_that_an_earlier_run_left_lent) {
    const std::string text = "Your keypad's keys were still set for Tapalight from an earlier run. Without Tapalight "
                             "running, such a key does nothing by itself. They are right again now.";
    CHECK(text.size() <= 200);  // what Windows asks of a message beside the clock
    for (const bool stillWanted : {true, false}) {
        Setup s;
        KeypadKeys(s.dir.path).apply(*s.pad, s.one);  // an earlier run, which never gave the key back
        CHECK(!s.keeper.news());
        CHECK(s.keeper.keep(stillWanted ? s.one : KeyWishes{}));
        CHECK(s.keeper.news() == text);
        CHECK(!s.keeper.problem());
        CHECK(s.keeper.keep({}) && s.keeper.keep(s.one));
        CHECK(s.keeper.news() == text);
    }
}

TEST(KeyKeeper_tells_of_left_keys_only_once_they_are_put_right) {
    Setup s;
    KeypadKeys(s.dir.path).apply(*s.pad, s.one);
    s.pad->refuses = 2;  // the left key is not written, once
    CHECK(!s.keeper.keep({}));
    CHECK(!s.keeper.news());
    CHECK(s.keeper.keep({}));
    CHECK(s.keeper.news().has_value());
}

TEST(KeyKeeper_tells_nothing_of_keys_it_lent_itself) {
    Setup s;
    CHECK(s.keeper.keep(s.one));
    s.absent = s.pad->failOnce = true;  // the keypad seemed gone, and was not
    CHECK(!s.keeper.keep(s.one));
    s.absent = false;
    CHECK(s.keeper.keep(s.one));
    CHECK(s.keeper.keep({}));
    CHECK(!s.keeper.news());
}

TEST(KeyKeeper_tells_nothing_when_the_keypad_had_forgotten_the_keys) {
    Setup s;
    KeypadKeys(s.dir.path).apply(*s.pad, s.one);
    s.pad->keys = SimulatedPort{}.keys;  // unplugged since
    CHECK(s.keeper.keep(s.one));
    CHECK(!s.keeper.news());
}

// As Quit, --quit from the installer, sleep and sign-out end: keep({}) and finish().
TEST(KeyKeeper_tells_nothing_after_a_run_that_gave_the_keys_back) {
    Setup s;
    CHECK(s.keeper.keep(s.one));
    CHECK(s.keeper.keep({}));
    s.keeper.finish();
    KeyKeeper next(s.dir.path, [&]() -> std::unique_ptr<LedPort> { return std::make_unique<Shared>(s.pad); },
                   s.keyboard);
    CHECK(next.keep(s.one));
    CHECK(next.keep({}));  // a second look, with the file saying that keys are lent
    CHECK(!next.news());
}

TEST(KeyKeeper_does_not_say_all_is_right_while_one_key_is_not) {
    Setup s;
    KeyWishes two = s.one;
    two[0] = neutralWish(0);
    KeypadKeys(s.dir.path).apply(*s.pad, two);  // an earlier run left two
    s.pad->keys[0][0x18] = 0x01;  // and a configurator then changed the right key's second layer
    CHECK(s.keeper.keep(s.one));
    CHECK(s.keeper.problem().value_or("").find("right key") != std::string::npos);
    CHECK(!s.keeper.news());
}
