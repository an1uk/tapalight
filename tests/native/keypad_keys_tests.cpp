// The user's own key assignments and the neutral keys lent to them. What matters most: a neutral key is
// never saved as the user's own, and an assignment made by anyone else is never overwritten.
#include <windows.h>

#include <climits>
#include <functional>
#include <initializer_list>
#include <memory>
#include <string>
#include <vector>

#include "check.h"
#include "core/keypad_keys.h"
#include "core/text.h"
#include "temp.h"

using namespace tl;

namespace {

constexpr int kRight = 0, kMiddle = 1, kLeft = 2, kPress = 3;

struct KeyPort : SimulatedPort {
    std::vector<int> writes;
    int failAfterWrites = INT_MAX;
    int deaf = -1;      // a key that accepts writes and does not change
    int unstable = -1;  // a key that reads differently each time
    int warped = -1;    // a byte that comes out differently at each write
    uint8_t reads = 0;
    std::function<void(int)> beforeWrite;

    Record readKey(int key) override {
        Record copy = SimulatedPort::readKey(key);
        if (key == unstable) copy[30] = reads++;
        return copy;
    }

    void writeKey(int key, const Record &record, const Record &original,
                  const std::optional<KeypadKey> &lent) override {
        (void)writeKeyPacket(key, record, original, lent);
        if (beforeWrite) beforeWrite(key);
        if (static_cast<int>(writes.size()) >= failAfterWrites) throw PortError("unplugged");
        writes.push_back(key);
        if (key != deaf) SimulatedPort::writeKey(key, record, original, lent);
        if (warped >= 0) keys[key][warped] ^= static_cast<uint8_t>(writes.size());
    }
};

const std::array<Record, kKeys> kOwn = SimulatedPort{}.keys;

KeyWishes take(std::initializer_list<int> controls) {
    KeyWishes wishes;
    for (int key : controls) wishes[key].keys = {wishes[key].now = neutralKey(key)};
    return wishes;
}

// The message apply() throws, or nothing if it threw no Damaged.
std::string damage(KeypadKeys &keys, LedPort &port, const KeyWishes &wishes) {
    try {
        keys.apply(port, wishes);
    } catch (const Damaged &e) {
        return e.what();
    }
    return {};
}

bool assignedOnDisk(const TempDir &dir) {
    return get(dir.path / L"keys.json").find("\"Assigned\": true") != std::string::npos;
}

}  // namespace

TEST(a_wished_key_becomes_neutral_and_goes_back_when_the_wish_goes) {
    TempDir dir;
    KeyPort port;
    KeypadKeys keys(dir.path);
    CHECK(!keys.owed());
    CHECK(keys.apply(port, take({kLeft, kRight})) == ((1u << kLeft) | (1u << kRight)));
    CHECK(port.keys[kLeft] == neutral(kLeft, kOwn[kLeft]));
    CHECK(port.keys[kRight] == neutral(kRight, kOwn[kRight]));
    CHECK(port.keys[kMiddle] == kOwn[kMiddle] && port.keys[kPress] == kOwn[kPress]);
    CHECK(keys.owed());
    CHECK(keys.apply(port, take({kLeft})) == 1u << kLeft);
    CHECK(port.keys[kRight] == kOwn[kRight]);
    CHECK(keys.owed());
    CHECK(keys.apply(port, {}) == 0);
    CHECK(port.keys == kOwn);
    CHECK(!keys.owed());
}

TEST(a_key_wished_for_later_is_taken_as_well) {
    TempDir dir;
    KeyPort port;
    KeypadKeys keys(dir.path);
    keys.apply(port, take({kLeft}));
    CHECK(keys.apply(port, take({kLeft, kPress})) == ((1u << kLeft) | (1u << kPress)));
    CHECK(port.writes == std::vector<int>{kLeft, kPress});
    keys.apply(port, {});
    CHECK(port.keys == kOwn);
}

TEST(without_a_wish_nothing_is_written_and_no_file_is_made) {
    TempDir dir;
    KeyPort port;
    KeypadKeys keys(dir.path);
    CHECK(keys.apply(port, {}) == 0);
    CHECK(port.writes.empty());
    CHECK(fs::is_empty(dir.path));
}

TEST(applying_the_same_wishes_again_writes_nothing) {
    TempDir dir;
    KeyPort port;
    KeypadKeys keys(dir.path);
    keys.apply(port, take({kLeft}));
    REQUIRE(DeleteFileW((dir.path / L"keys.json.tmp").c_str()) || GetLastError() == ERROR_FILE_NOT_FOUND);
    // A folder in the way of the temporary file makes any further save fail.
    fs::create_directory(dir.path / L"keys.json.tmp");
    CHECK(keys.apply(port, take({kLeft})) == 1u << kLeft);
    CHECK(port.writes.size() == 1);
}

TEST(a_key_that_reads_differently_twice_stops_everything) {
    TempDir dir;
    KeyPort port;
    port.unstable = kPress;
    KeypadKeys keys(dir.path);
    CHECK_THROWS(keys.apply(port, take({kRight})), PortError);
    CHECK(port.writes.empty());
    CHECK(!keys.owed());
}

TEST(a_neutral_key_set_by_the_user_is_used_as_it_is) {
    TempDir dir;
    KeyPort port;
    port.keys[kLeft] = neutral(kLeft, kOwn[kLeft]);
    const auto own = port.keys;
    KeypadKeys keys(dir.path);
    CHECK(keys.apply(port, take({kLeft})) == 1u << kLeft);
    CHECK(port.writes.empty());
    CHECK(!keys.owed());
    CHECK(fs::is_empty(dir.path));
    // Nor is it "restored" beside one that is ours.
    CHECK(keys.apply(port, take({kLeft, kMiddle})) == ((1u << kLeft) | (1u << kMiddle)));
    CHECK(keys.apply(port, {}) == 0);
    CHECK(port.keys == own);
    CHECK(port.writes == std::vector<int>{kMiddle, kMiddle});
}

namespace {

KeyWish mediaKey(uint8_t code) { return {{{kMediaMode, code}}, {kMediaMode, code}}; }

}  // namespace

TEST(a_media_key_the_keypad_sends_by_itself_is_left_to_it) {
    TempDir dir;
    KeyPort port;
    KeypadKeys keys(dir.path);
    KeyWishes wishes{};
    wishes[kPress] = mediaKey(8);
    CHECK(keys.apply(port, wishes) == 0);
    CHECK(port.writes.empty() && !keys.owed());
    wishes[kPress] = mediaKey(12);  // not what this one sends
    CHECK(keys.apply(port, wishes) == 0);
    CHECK(port.keys[kPress] == lending({kMediaMode, 12}, kOwn[kPress]));
    CHECK(keys.owed());
    CHECK(keys.apply(port, wishes) == 0);
    CHECK(port.writes == std::vector{kPress});
    wishes[kPress] = mediaKey(8);  // its own again
    CHECK(keys.apply(port, wishes) == 0);
    CHECK(port.keys == kOwn);
    CHECK(!keys.owed());
}

TEST(the_same_value_in_another_mode_is_no_media_key) {
    TempDir dir;
    KeyPort port;
    const Record own = port.keys[kPress] = lending({kKeyboardMode, 8}, kOwn[kPress]);
    KeypadKeys keys(dir.path);
    KeyWishes wishes{};
    wishes[kPress] = mediaKey(8);
    keys.apply(port, wishes);
    CHECK(sends(port.keys[kPress], {kMediaMode, 8}));
    keys.apply(port, {});
    CHECK(port.keys[kPress] == own);
}

TEST(a_lent_media_key_left_by_a_crash_is_known_as_ours) {
    TempDir dir;
    KeyPort port;
    KeyWishes wishes{};
    wishes[kLeft] = mediaKey(8);
    KeypadKeys(dir.path).apply(port, wishes);
    REQUIRE(port.keys != kOwn);
    KeypadKeys(dir.path).apply(port, {});
    CHECK(port.keys == kOwn);
}

TEST(a_control_whose_shortcut_changes_is_not_taken_for_someone_elses) {
    TempDir dir;
    KeyPort port;
    KeypadKeys keys(dir.path);
    for (uint8_t code = 0x04; code < 0x0A; code++) {
        KeyWishes wishes{};
        wishes[kLeft].keys = {wishes[kLeft].now = {kKeyboardMode, 1, code}};
        CHECK(keys.apply(port, wishes, code % 2) == 0);
        CHECK(!keys.notice());
        CHECK(sends(port.keys[kLeft], wishes[kLeft].now));
    }
    keys.apply(port, {});
    CHECK(port.keys == kOwn);
}

TEST(the_users_own_records_are_on_disk_before_the_first_write) {
    TempDir dir;
    KeyPort port;
    int checked = 0;
    port.beforeWrite = [&](int) {
        checked++;
        CHECK(KeypadKeys(dir.path).owed());
        const std::string text = get(dir.path / L"keys.json");
        CHECK(text.find("01000000E2046C070807080764000000030000000E00000003") != std::string::npos);
        CHECK(text.find("01000000006E") == std::string::npos);  // F19 and F21, which these two are given
        CHECK(text.find("010000000070") == std::string::npos);
    };
    KeypadKeys keys(dir.path);
    keys.apply(port, take({kRight, kLeft}));
    CHECK(checked == 2);
}

TEST(nothing_is_written_if_the_records_cannot_be_saved) {
    TempDir dir;
    fs::create_directory(dir.path / L"keys.json.tmp");
    KeyPort port;
    KeypadKeys keys(dir.path);
    CHECK_THROWS(keys.apply(port, take({kLeft})), FileError);
    CHECK(port.writes.empty());
}

TEST(a_crash_between_the_file_and_the_first_write_loses_nothing) {
    TempDir dir;
    KeyPort port;
    port.failAfterWrites = 0;
    CHECK_THROWS(KeypadKeys(dir.path).apply(port, take({kLeft})), PortError);
    CHECK(port.keys == kOwn);
    port.failAfterWrites = INT_MAX;
    KeypadKeys next(dir.path);
    CHECK(next.owed());
    CHECK(next.apply(port, {}) == 0);
    CHECK(port.writes.empty());
    CHECK(port.keys == kOwn);
    CHECK(!next.owed());
}

TEST(a_crash_after_two_of_three_writes_is_recovered_from) {
    TempDir dir;
    KeyPort port;
    port.failAfterWrites = 2;
    CHECK_THROWS(KeypadKeys(dir.path).apply(port, take({kRight, kMiddle, kLeft})), PortError);
    CHECK(port.keys[kMiddle] != kOwn[kMiddle] && port.keys[kLeft] == kOwn[kLeft]);
    port.failAfterWrites = INT_MAX;
    KeypadKeys next(dir.path);
    CHECK(next.apply(port, take({kRight, kMiddle, kLeft})) == 7);
    CHECK(next.apply(port, {}) == 0);
    CHECK(port.keys == kOwn);
}

TEST(a_restore_cut_short_stays_owed) {
    TempDir dir;
    KeyPort port;
    KeypadKeys keys(dir.path);
    keys.apply(port, take({kRight, kMiddle}));
    port.failAfterWrites = 3;
    CHECK_THROWS(keys.apply(port, {}), PortError);
    CHECK(keys.owed());
    port.failAfterWrites = INT_MAX;
    KeypadKeys(dir.path).apply(port, {});
    CHECK(port.keys == kOwn);
    CHECK(!keys.owed());
}

TEST(after_a_replug_the_neutral_keys_are_given_again) {
    TempDir dir;
    KeyPort port;
    KeypadKeys keys(dir.path);
    keys.apply(port, take({kLeft, kMiddle}));
    port.keys = kOwn;
    CHECK(keys.apply(port, take({kLeft, kMiddle})) == ((1u << kLeft) | (1u << kMiddle)));
    CHECK(port.keys[kLeft] == neutral(kLeft, kOwn[kLeft]));
    port.keys = kOwn;
    const size_t before = port.writes.size();
    CHECK(keys.apply(port, {}) == 0);
    CHECK(port.writes.size() == before);
    CHECK(!keys.owed());
}

TEST(a_write_that_does_not_read_back_throws_and_stays_owed) {
    TempDir dir;
    KeyPort port;
    port.deaf = kLeft;
    KeypadKeys keys(dir.path);
    CHECK_THROWS(keys.apply(port, take({kLeft})), PortError);
    CHECK(keys.owed());
    port.deaf = -1;
    keys.apply(port, take({kLeft}));
    port.deaf = kLeft;
    CHECK_THROWS(keys.apply(port, {}), PortError);
    CHECK(keys.owed());
    CHECK(assignedOnDisk(dir));
}

TEST(an_assignment_made_by_something_else_is_never_overwritten) {
    TempDir dir;
    KeyPort port;
    KeypadKeys keys(dir.path);
    keys.apply(port, take({kLeft, kRight}));
    Record theirs = kOwn[kLeft];
    theirs[20] = 0x55;
    port.keys[kLeft] = theirs;
    port.writes.clear();
    CHECK(keys.apply(port, take({kLeft, kRight})) == 1u << kRight);
    REQUIRE(keys.notice());  // or the user would not know why its action is not done
    CHECK(keys.notice()->find("left key") != std::string::npos);
    CHECK(keys.apply(port, take({kLeft})) == 0);  // and not taken for the user's own while assigned
    CHECK(keys.apply(port, take({kLeft})) == 0);
    CHECK(keys.apply(port, {}) == 0);
    CHECK(!keys.notice());
    CHECK(port.keys[kLeft] == theirs);
    CHECK(port.keys[kRight] == kOwn[kRight]);
    CHECK(port.writes == std::vector<int>{kRight});
    CHECK(!keys.owed());
}

TEST(a_new_assignment_is_the_users_own_once_nothing_is_owed) {
    TempDir dir;
    KeyPort port;
    KeypadKeys keys(dir.path);
    keys.apply(port, take({kLeft}));
    keys.apply(port, {});
    port.keys[kLeft][20] = 0x55;
    const auto own = port.keys;
    CHECK(keys.apply(port, take({kLeft})) == 1u << kLeft);
    keys.apply(port, {});
    CHECK(port.keys == own);
}

TEST(a_damaged_file_with_a_neutral_key_showing_writes_nothing) {
    TempDir dir;
    KeyPort port;
    port.keys[kPress] = neutral(kPress, kOwn[kPress]);
    const fs::path file = dir.path / L"keys.json";
    put(file, "{broken");
    KeypadKeys keys(dir.path);
    const std::string expected = "Your saved key assignments are damaged. Unplug the keypad, delete " +
                                 utf8(file.native()) + ", then plug it in again.";
    CHECK(keys.owed());
    CHECK(damage(keys, port, take({kLeft})) == expected);
    CHECK(damage(keys, port, {}) == expected);
    CHECK(port.writes.empty());
    CHECK(get(file) == "{broken");
    CHECK(keys.owed());
}

TEST(a_damaged_file_with_no_neutral_key_showing_is_set_aside) {
    for (const bool wish : {false, true}) {
        TempDir dir;
        KeyPort port;
        put(dir.path / L"keys.json", "{broken");
        KeypadKeys keys(dir.path);
        CHECK(keys.apply(port, wish ? take({kLeft}) : KeyWishes{}) == (wish ? 1u << kLeft : 0u));
        CHECK(get(dir.path / L"keys.json.damaged-1") == "{broken");
        CHECK(keys.owed() == wish);
        keys.apply(port, {});
        CHECK(port.keys == kOwn);
        CHECK(!keys.owed());
    }
}

TEST(anything_but_a_flag_and_six_whole_records_is_damaged) {
    TempDir dir;
    KeyPort port;
    KeypadKeys(dir.path).apply(port, take({kLeft}));
    const fs::path file = dir.path / L"keys.json";
    const std::string good = get(file);
    const auto with = [&](std::string_view from, std::string_view to) {
        std::string text = good;
        const size_t at = text.find(from);
        REQUIRE(at != std::string::npos);
        return text.replace(at, from.size(), to);
    };
    for (const std::string &bad : {std::string(), std::string("[]"), with("true", "1"), with("Assigned", "assigned"),
                                   with("Records", "records"), with("01000000E2", "01000000"),
                                   with("01000000E2", "0100000GE2"), with("[", "[\"00\","), good.substr(0, 200)}) {
        put(file, bad);
        CHECK(!damage(*std::make_unique<KeypadKeys>(dir.path), port, {}).empty());
    }
    put(file, good);
    KeypadKeys(dir.path).apply(port, {});
    CHECK(port.keys == kOwn);
}

TEST(a_locked_key_file_counts_as_owed_and_stops_every_write) {
    TempDir dir;
    KeyPort port;
    KeypadKeys keys(dir.path);
    keys.apply(port, take({kLeft}));
    keys.apply(port, {});
    port.writes.clear();
    HANDLE held =
        CreateFileW((dir.path / L"keys.json").c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    REQUIRE(held != INVALID_HANDLE_VALUE);
    CHECK(keys.owed());
    CHECK_THROWS(keys.apply(port, take({kLeft})), FileError);
    CHECK(port.writes.empty());
    CloseHandle(held);
    CHECK(!keys.owed());
}

TEST(our_key_in_a_record_changed_elsewhere_is_still_ours) {
    TempDir dir;
    KeyPort port;
    KeypadKeys keys(dir.path);
    keys.apply(port, take({kLeft, kRight}));
    port.keys[kLeft][0x18] = 0x01;  // a configurator changed its second layer
    const Record changed = port.keys[kLeft];
    port.writes.clear();
    CHECK(keys.apply(port, take({kLeft, kRight})) == ((1u << kLeft) | (1u << kRight)));  // it does send F21
    CHECK(!keys.notice());
    CHECK(keys.apply(port, take({kRight})) == 1u << kRight);  // the others keep working
    REQUIRE(keys.notice());
    CHECK(keys.notice()->find("left key") != std::string::npos);
    CHECK_THROWS(keys.apply(port, {}), PortError);
    CHECK(port.keys[kRight] == kOwn[kRight]);
    CHECK(port.keys[kLeft] == changed);
    CHECK(keys.owed() && assignedOnDisk(dir));
    CHECK_THROWS(KeypadKeys(dir.path).apply(port, {}), PortError);  // as --quit does
    CHECK(port.writes == std::vector<int>{kRight});
    port.keys = kOwn;  // replugged
    CHECK(keys.apply(port, {}) == 0);
    CHECK(!keys.owed() && !keys.notice());
}

TEST(a_neutral_key_of_the_users_own_in_a_changed_record_is_not_owed) {
    TempDir dir;
    KeyPort port;
    port.keys[kLeft] = neutral(kLeft, kOwn[kLeft]);
    KeypadKeys keys(dir.path);
    keys.apply(port, take({kLeft, kRight}));
    port.keys[kLeft][0x18] = 0x01;
    CHECK(keys.apply(port, take({kLeft, kRight})) == ((1u << kLeft) | (1u << kRight)));
    CHECK(keys.apply(port, {}) == 0);
    CHECK(!keys.owed());
}

TEST(a_write_that_reads_back_as_something_else_stays_owed_at_every_try) {
    for (const int at : {5, 0x10, 0x14, 0x15}) {
        TempDir dir;
        KeyPort port;
        KeypadKeys keys(dir.path);
        port.warped = at;
        CHECK_THROWS(keys.apply(port, take({kLeft})), PortError);
        CHECK_THROWS(keys.apply(port, take({kLeft})), PortError);
        CHECK_THROWS(keys.apply(port, {}), PortError);
        CHECK(keys.owed());
        port.warped = -1;
        CHECK(keys.apply(port, {}) == 0);
        CHECK(port.keys == kOwn);
        CHECK(!keys.owed());
    }
}

// Keys of the keypad's own that are lent instead of a neutral one while some app is in front.

namespace {

constexpr KeypadKey kRightCtrl{kKeyboardMode, 0x10}, kSpace{kKeyboardMode, 0, 0x2C};

// Dictation, as it is with that key wanted now.
KeyWish dictates(int key, const KeypadKey &now, bool realOnly = false) {
    return {{neutralKey(key), kRightCtrl, kSpace}, now, realOnly};
}

struct Lender {
    TempDir dir;
    KeyPort port;
    KeypadKeys keys{dir.path};
    KeyWishes wishes{};

    unsigned give(const KeypadKey &now, bool everything = true) {
        wishes[kMiddle] = dictates(kMiddle, now, now == kRightCtrl);
        return keys.apply(port, wishes, everything);
    }
    unsigned neutralNow(bool everything = true) { return give(neutralKey(kMiddle), everything); }
    // As if someone had set the middle key so.
    Record set(const Record &record) { return port.keys[kMiddle] = record; }
};

}  // namespace

TEST(a_shortcut_is_lent_and_taken_back) {
    Lender l;
    CHECK(l.neutralNow() == 1u << kMiddle);
    CHECK(l.keys.lent(kMiddle) == neutralKey(kMiddle));
    CHECK(l.give(kRightCtrl) == 1u << kMiddle);  // still Tapalight's, to hear a press that came before
    CHECK(l.port.keys[kMiddle] == lending(kRightCtrl, kOwn[kMiddle]));
    CHECK(l.keys.lent(kMiddle) == kRightCtrl);
    CHECK(l.keys.replaced() == std::vector{neutralKey(kMiddle)});
    l.neutralNow();
    CHECK(l.port.keys[kMiddle] == neutral(kMiddle, kOwn[kMiddle]));
    CHECK(l.keys.replaced() == std::vector{kRightCtrl});
    l.give(kRightCtrl);
    CHECK(l.keys.apply(l.port, {}) == 0);
    CHECK(l.port.keys == kOwn);
    CHECK(!l.keys.owed() && !l.keys.lent(kMiddle));
}

TEST(a_change_of_apps_writes_nothing_to_disk) {
    Lender l;
    l.neutralNow();
    fs::remove(l.dir.path / L"keys.json.tmp");
    fs::create_directory(l.dir.path / L"keys.json.tmp");  // any further save fails
    for (const KeypadKey &key : {kRightCtrl, kSpace, neutralKey(kMiddle), kRightCtrl}) {
        l.give(key, false);
        CHECK(sends(l.port.keys[kMiddle], key));
    }
}

TEST(only_the_control_concerned_is_read_and_written_for_a_change_of_apps) {
    Lender l;
    l.wishes[kLeft] = take({kLeft})[kLeft];
    l.neutralNow();
    l.port.writes.clear();
    l.port.unstable = kLeft;  // it would be seen if it were read
    CHECK(l.give(kRightCtrl, false) == ((1u << kMiddle) | (1u << kLeft)));
    CHECK(l.port.writes == std::vector{kMiddle});
    l.port.unstable = kMiddle;
    CHECK(l.give(kRightCtrl, false) == ((1u << kMiddle) | (1u << kLeft)));  // nothing to change
    CHECK_THROWS(l.give(kRightCtrl), PortError);
}

TEST(every_key_that_may_be_lent_is_on_disk_before_the_first_write) {
    Lender l;
    int checked = 0;
    l.port.beforeWrite = [&](int) {
        checked++;
        const std::string text = get(l.dir.path / L"keys.json");
        for (const char *lent : {"\"011000\"", "\"01002C\""})
            CHECK(text.find(lent) != std::string::npos);
        CHECK(KeypadKeys(l.dir.path).owed());
    };
    l.give(kRightCtrl);
    CHECK(checked == 1);
}

TEST(a_shortcut_left_by_a_crash_is_known_as_ours) {
    for (const KeypadKey &left : {kRightCtrl, kSpace}) {
        Lender l;
        l.give(left);
        KeypadKeys next(l.dir.path);
        CHECK(next.apply(l.port, {}) == 0);
        CHECK(l.port.keys == kOwn);
        CHECK(!next.owed());
        CHECK(next.replaced() == std::vector{left});  // which may still be down
    }
    Lender l;
    l.give(kRightCtrl);
    KeypadKeys next(l.dir.path);  // with another shortcut wanted by now
    KeyWishes wishes{};
    wishes[kMiddle] = {{neutralKey(kMiddle), kSpace}, kSpace, false};
    CHECK(next.apply(l.port, wishes) == 1u << kMiddle);
    CHECK(sends(l.port.keys[kMiddle], kSpace));
    KeypadKeys(l.dir.path).apply(l.port, {});
    CHECK(l.port.keys == kOwn);
}

TEST(a_crash_in_the_middle_of_a_change_loses_nothing) {
    Lender l;
    l.neutralNow();
    l.port.failAfterWrites = 1;
    CHECK_THROWS(l.give(kRightCtrl), PortError);
    l.port.failAfterWrites = INT_MAX;
    for (const KeypadKey &there : {neutralKey(kMiddle), kRightCtrl}) {  // written or not, before the answer was lost
        l.set(lending(there, kOwn[kMiddle]));
        KeypadKeys(l.dir.path).apply(l.port, l.wishes);
        CHECK(sends(l.port.keys[kMiddle], kRightCtrl));
    }
    KeypadKeys(l.dir.path).apply(l.port, {});
    CHECK(l.port.keys == kOwn);
}

TEST(a_write_that_was_done_though_the_answer_was_lost_is_ours) {
    Lender l;
    l.neutralNow();
    l.port.failAfterWrites = 1;
    CHECK_THROWS(l.give(kRightCtrl, false), PortError);
    l.port.failAfterWrites = INT_MAX;
    l.set(lending(kRightCtrl, kOwn[kMiddle]));
    l.neutralNow(false);
    CHECK(sends(l.port.keys[kMiddle], neutralKey(kMiddle)));
    CHECK(!l.keys.notice());
}

TEST(the_file_of_0_3_1_is_read) {
    Lender l;
    l.neutralNow();
    const fs::path file = l.dir.path / L"keys.json";
    std::string text = get(file);
    const size_t lent = text.find(",\n  \"Lent\"");
    REQUIRE(lent != std::string::npos);
    const std::string old = text.substr(0, lent) + "\n}";  // all that 0.3.0 and 0.3.1 wrote, and all they look for
    put(file, old);
    KeypadKeys next(l.dir.path);
    CHECK(next.apply(l.port, l.wishes) == 1u << kMiddle);
    CHECK(get(file).find("Lent") != std::string::npos);  // before a shortcut is lent
    put(file, old);
    KeypadKeys(l.dir.path).apply(l.port, {});
    CHECK(l.port.keys == kOwn);
}

TEST(a_list_of_lent_keys_that_is_no_such_list_is_damaged) {
    Lender l;
    l.neutralNow();
    const fs::path file = l.dir.path / L"keys.json";
    const std::string good = get(file);
    for (const auto &[from, to] : {std::pair{"\"011000\"", "\"0110\""}, std::pair{"\"011000\"", "7"},
                                   std::pair{"\"Lent\": [", "\"Lent\": [[],"}}) {
        std::string bad = good;
        const size_t at = bad.find(from);
        REQUIRE(at != std::string::npos);
        put(file, bad.replace(at, std::string_view(from).size(), to));
        CHECK(!damage(*std::make_unique<KeypadKeys>(l.dir.path), l.port, {}).empty());
    }
}

TEST(a_damaged_file_with_a_lent_shortcut_showing_writes_nothing) {
    Lender l;
    l.give(kRightCtrl);
    put(l.dir.path / L"keys.json", "{broken");
    l.port.writes.clear();
    KeypadKeys next(l.dir.path);
    CHECK(!damage(next, l.port, l.wishes).empty());
    CHECK(!damage(next, l.port, {}).empty());
    CHECK(l.port.writes.empty());
}

TEST(a_key_changed_by_someone_while_a_shortcut_is_lent_is_never_overwritten) {
    const KeypadKey others[] = {{kMediaMode, 8}, {kKeyboardMode, 0x01, 0x04}, kSpace, neutralKey(kMiddle)};
    for (const KeypadKey &other : others) {  // the last two are ones Tapalight lends as well
        Lender l;
        l.give(kRightCtrl);
        const Record theirs = l.set(lending(other, kOwn[kMiddle]));
        l.port.writes.clear();
        l.give(kRightCtrl);
        CHECK(l.keys.notice().has_value());
        CHECK(!l.keys.lent(kMiddle));
        l.neutralNow();
        l.neutralNow(false);
        l.give(kSpace, false);
        CHECK(l.keys.apply(l.port, {}) == 0);
        CHECK(l.port.keys[kMiddle] == theirs);
        CHECK(l.port.writes.empty());
        CHECK(!l.keys.owed());
    }
}

TEST(a_key_changed_twice_by_someone_is_never_overwritten) {
    for (const KeypadKey &second : {neutralKey(kMiddle), kRightCtrl, kSpace}) {  // which Tapalight lends as well
        Lender l;
        l.give(kRightCtrl);
        l.set(lending({kMediaMode, 8}, kOwn[kMiddle]));
        l.give(kRightCtrl);
        CHECK(l.keys.notice().has_value());
        const Record theirs = l.set(lending(second, kOwn[kMiddle]));
        l.port.writes.clear();
        l.give(kRightCtrl);
        l.neutralNow();
        l.give(kSpace);
        l.keys.apply(l.port, {});
        CHECK(l.port.keys[kMiddle] == theirs);
        CHECK(l.port.writes.empty());
    }
}

TEST(a_lent_key_that_someone_has_replaced_may_still_be_down) {
    Lender l;
    l.give(kRightCtrl);
    l.set(lending({kMediaMode, 8}, kOwn[kMiddle]));
    l.give(kRightCtrl);
    CHECK(l.keys.replaced() == std::vector{kRightCtrl});
    l.give(kRightCtrl);
    CHECK(l.keys.replaced().empty());
}

TEST(a_neutral_key_kept_for_a_press_under_way_is_still_ours) {
    Lender l;
    l.neutralNow();
    l.wishes[kMiddle] = {{{kMediaMode, 12}}, neutralKey(kMiddle)};  // its own function, once the press has ended
    CHECK(l.keys.apply(l.port, l.wishes) == 1u << kMiddle);
    CHECK(sends(l.port.keys[kMiddle], neutralKey(kMiddle)));
    CHECK(l.keys.owed());
    l.keys.apply(l.port, {});
    CHECK(l.port.keys == kOwn);
    CHECK(!l.keys.owed());
}

TEST(what_is_only_to_be_seen_has_its_neutral_key) {
    TempDir dir;
    KeyPort port;
    KeypadKeys keys(dir.path);
    KeyWishes wishes{};
    wishes[kLeft].keys = {wishes[kLeft].now = {kKeyboardMode, 1, 0x06}};
    wishes[kPress] = mediaKey(8);  // which it does by itself
    CHECK(keys.apply(port, wishes) == 0);
    for (KeyWish &wish : wishes) wish.shown = !wish.keys.empty();
    CHECK(keys.apply(port, wishes, false) == 1u << kLeft);
    CHECK(sends(port.keys[kLeft], neutralKey(kLeft)));
    CHECK(port.keys[kPress] == kOwn[kPress]);
    for (KeyWish &wish : wishes) wish.shown = false;
    CHECK(keys.apply(port, wishes, false) == 0);
    CHECK(sends(port.keys[kLeft], wishes[kLeft].now));
}

// A media key that was lent looks like one of the user's own.
TEST(a_damaged_file_that_is_set_aside_is_told_of) {
    TempDir dir;
    KeyPort port;
    port.keys[kLeft] = lending({kMediaMode, 12}, kOwn[kLeft]);
    put(dir.path / L"keys.json", "{broken");
    KeypadKeys keys(dir.path);
    for (int i = 0; i < 2; i++) {
        keys.apply(port, take({kRight}));
        CHECK(keys.notice().value_or("").find("unplug the keypad") != std::string::npos);
    }
}

TEST(a_lent_shortcut_in_a_record_changed_elsewhere_is_still_ours) {
    Lender l;
    l.give(kRightCtrl);
    Record changed = l.port.keys[kMiddle];
    changed[0x18] ^= 1;  // the second layer
    l.set(changed);
    l.give(kRightCtrl);
    CHECK(!l.keys.notice());
    l.neutralNow();
    CHECK(l.keys.notice().has_value());
    CHECK_THROWS(l.keys.apply(l.port, {}), PortError);
    CHECK(l.keys.owed());
    CHECK_THROWS(KeypadKeys(l.dir.path).apply(l.port, {}), PortError);
    CHECK(l.port.keys[kMiddle] == changed);
    l.port.keys = kOwn;  // replugged
    KeypadKeys(l.dir.path).apply(l.port, {});
    CHECK(!KeypadKeys(l.dir.path).owed());
}

TEST(a_control_that_is_Right_Ctrl_by_itself_is_left_so_where_that_is_wanted) {
    Lender l;
    const Record own = l.set(lending(kRightCtrl, kOwn[kMiddle]));
    CHECK(l.give(kRightCtrl) == 1u << kMiddle);
    CHECK(l.port.writes.empty());
    CHECK(l.keys.lent(kMiddle) == kRightCtrl);
    l.neutralNow(false);
    CHECK(sends(l.port.keys[kMiddle], neutralKey(kMiddle)));
    l.give(kRightCtrl, false);
    CHECK(l.port.keys[kMiddle] == own);
    CHECK(l.keys.owed());  // so that a change of apps writes nothing to disk
    l.neutralNow();
    l.keys.apply(l.port, {});
    CHECK(l.port.keys[kMiddle] == own);
    CHECK(!l.keys.owed());
}

TEST(a_neutral_key_set_by_the_user_gives_way_only_where_nothing_else_is_heard) {
    Lender l;
    const Record own = l.set(neutral(kMiddle, kOwn[kMiddle]));
    l.neutralNow();
    CHECK(l.give(kSpace) == 1u << kMiddle);  // Tapalight can send that by itself
    CHECK(l.port.writes.empty());
    CHECK(l.keys.lent(kMiddle) == neutralKey(kMiddle));
    l.give(kRightCtrl);
    CHECK(sends(l.port.keys[kMiddle], kRightCtrl));
    l.neutralNow();
    CHECK(l.port.keys[kMiddle] == own);
}

TEST(two_controls_are_lent_the_same_shortcut) {
    Lender l;
    l.wishes[kLeft] = dictates(kLeft, kRightCtrl, true);
    CHECK(l.give(kRightCtrl) == ((1u << kLeft) | (1u << kMiddle)));
    CHECK(sends(l.port.keys[kLeft], kRightCtrl) && sends(l.port.keys[kMiddle], kRightCtrl));
    l.keys.apply(l.port, {});
    CHECK(l.port.keys == kOwn);
}

TEST(a_replug_is_seen_by_the_key_that_was_lent) {
    Lender l;
    l.give(kRightCtrl);
    l.port.keys = kOwn;
    l.give(kRightCtrl);
    CHECK(sends(l.port.keys[kMiddle], kRightCtrl));
    CHECK(l.keys.replaced() == std::vector{kRightCtrl});  // Windows may not have been told that it is up
    l.give(kRightCtrl);
    CHECK(l.keys.replaced().empty());
}

TEST(a_neutral_key_left_by_an_earlier_run_is_found) {
    for (const bool stillWanted : {false, true}) {
        TempDir dir;
        KeyPort port;
        KeypadKeys(dir.path).apply(port, take({kLeft}));  // which ends without giving it back
        KeypadKeys next(dir.path);
        CHECK(!next.foundLeft());  // nothing is known before the keypad is looked at
        next.apply(port, stillWanted ? take({kLeft}) : KeyWishes{});
        CHECK(next.foundLeft());
        next.apply(port, {});
        CHECK(next.foundLeft());  // for as long as this runs
        CHECK(port.keys == kOwn);
    }
}

TEST(what_this_run_lent_itself_is_never_found_left) {
    TempDir dir;
    KeyPort port;
    KeypadKeys keys(dir.path);
    keys.apply(port, take({kLeft, kMiddle}));
    keys.forgetLent();  // as after a keypad that seemed gone and was not
    keys.apply(port, take({kLeft}));
    keys.apply(port, {});
    CHECK(!keys.foundLeft());
}

TEST(keys_that_the_keypad_has_forgotten_are_not_found_left) {
    TempDir dir;
    KeyPort port;
    KeypadKeys(dir.path).apply(port, take({kLeft}));
    port.keys = kOwn;  // unplugged since, or without power
    KeypadKeys next(dir.path);
    REQUIRE(next.owed());
    next.apply(port, take({kLeft}));
    CHECK(!next.foundLeft());
}

TEST(a_shortcut_left_by_an_earlier_run_is_not_found_left) {
    Lender l;
    l.give(kRightCtrl);
    KeypadKeys next(l.dir.path);
    next.apply(l.port, {});
    CHECK(!next.foundLeft());  // it did something meanwhile
    CHECK(l.port.keys == kOwn);
}

TEST(a_neutral_key_of_the_users_own_is_not_found_left) {
    TempDir dir;
    KeyPort port;
    port.keys[kLeft] = neutral(kLeft, kOwn[kLeft]);
    const auto own = port.keys;
    KeypadKeys(dir.path).apply(port, take({kLeft, kMiddle}));
    port.keys = own;  // replugged
    KeypadKeys next(dir.path);
    next.apply(port, take({kLeft, kMiddle}));
    CHECK(!next.foundLeft());
}

TEST(a_look_that_could_not_be_finished_is_not_the_first) {
    TempDir dir;
    KeyPort port;
    KeypadKeys(dir.path).apply(port, take({kLeft}));
    KeypadKeys next(dir.path);
    port.unstable = kPress;
    CHECK_THROWS(next.apply(port, take({kLeft})), PortError);
    CHECK(!next.foundLeft());
    port.unstable = -1;
    next.apply(port, take({kLeft}));
    CHECK(next.foundLeft());
}

TEST(a_key_of_ours_in_a_record_that_someone_changed_is_not_found_left) {
    TempDir dir;
    KeyPort port;
    KeypadKeys(dir.path).apply(port, take({kLeft}));
    port.keys[kLeft][0x18] = 0x01;  // a configurator changed its second layer
    KeypadKeys next(dir.path);
    next.apply(port, take({kLeft}));
    CHECK(!next.foundLeft());  // Tapalight writes nothing there, so it could not say it had put it right
}
