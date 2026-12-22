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

    void writeKey(int key, const Record &record, const Record &original) override {
        (void)writeKeyPacket(key, record, original);
        if (beforeWrite) beforeWrite(key);
        if (static_cast<int>(writes.size()) >= failAfterWrites) throw PortError("unplugged");
        writes.push_back(key);
        if (key != deaf) SimulatedPort::writeKey(key, record, original);
        if (warped >= 0) keys[key][warped] ^= static_cast<uint8_t>(writes.size());
    }
};

const std::array<Record, kKeys> kOwn = SimulatedPort{}.keys;

KeyWishes take(std::initializer_list<int> controls) {
    KeyWishes wishes;
    for (int key : controls) wishes[key].take = true;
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

TEST(a_media_key_the_keypad_sends_by_itself_is_left_to_it) {
    TempDir dir;
    KeyPort port;
    KeypadKeys keys(dir.path);
    KeyWishes wishes = take({kPress});
    wishes[kPress].media = 8;
    CHECK(keys.apply(port, wishes) == 0);
    CHECK(port.writes.empty() && !keys.owed());
    wishes[kPress].media = 12;  // not what this one sends
    CHECK(keys.apply(port, wishes) == 1u << kPress);
    wishes[kPress].media = 8;  // its own again
    CHECK(keys.apply(port, wishes) == 0);
    CHECK(port.keys == kOwn);
    CHECK(!keys.owed());
}

TEST(the_same_value_in_another_mode_is_no_media_key) {
    TempDir dir;
    KeyPort port;
    port.keys[kPress][16] = 1;
    KeypadKeys keys(dir.path);
    KeyWishes wishes = take({kPress});
    wishes[kPress].media = 8;
    CHECK(keys.apply(port, wishes) == 1u << kPress);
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
