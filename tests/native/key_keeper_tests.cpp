// Lending keys over a connection that may be stale or absent.
#include <algorithm>
#include <memory>
#include <vector>

#include "check.h"
#include "core/key_keeper.h"
#include "temp.h"

using namespace tl;

namespace {

struct Shared : LedPort {
    std::shared_ptr<SimulatedPort> pad;
    explicit Shared(std::shared_ptr<SimulatedPort> p) : pad(std::move(p)) {}
    Record read(int led) override { return pad->read(led); }
    void write(int led, const Record &record, const Record &original) override { pad->write(led, record, original); }
    Record readKey(int key) override { return pad->readKey(key); }
    void writeKey(int key, const Record &record, const Record &original,
                  const std::optional<KeypadKey> &lent) override {
        pad->writeKey(key, record, original, lent);
    }
};

struct Shown : Keyboard {
    std::vector<KeypadKey> held, letGone;
    bool down(const KeypadKey &key) override { return std::ranges::find(held, key) != held.end(); }
    void letGo(const KeypadKey &key) override {
        std::erase(held, key);
        letGone.push_back(key);
    }
};

KeyWish neutralWish(int key) { return {{neutralKey(key)}, neutralKey(key), false, {}}; }

struct Setup {
    TempDir dir;
    std::shared_ptr<Shown> keyboard = std::make_shared<Shown>();
    std::shared_ptr<SimulatedPort> pad = std::make_shared<SimulatedPort>();
    int connects = 0;
    bool absent = false;
    KeyKeeper keeper{dir.path, [this]() -> std::unique_ptr<LedPort> {
                         ++connects;
                         if (absent) throw PortError("No FiiO KB1 found.");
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
    media[2] = neutralWish(2);
    media[2].media = 14;  // which the left key sends by itself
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
        elsewhere[1] = inFront[1] = {{neutralKey(1), kRightCtrl}, neutralKey(1), false, {}};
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
