// The saved lighting and the painting of the keypad. What matters most: a status colour is never saved
// as the user's own, and the user's own lighting is never overwritten or lost.
#include <windows.h>

#include <algorithm>
#include <climits>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "check.h"
#include "temp.h"
#include "core/lighting.h"
#include "core/text.h"

using namespace tl;

namespace {

// Made-up record: 16 header bytes, then a first slot with the given mode and colour.
Record record(uint8_t mode, uint32_t rgb, uint8_t seed) {
    Record r{};
    for (int i = 0; i < 16; i++) r[i] = static_cast<uint8_t>(seed + i);
    r[0x10] = mode;
    r[0x12] = r[0x13] = 0x64;
    r[0x14] = static_cast<uint8_t>(rgb >> 16);
    r[0x15] = static_cast<uint8_t>(rgb >> 8);
    r[0x16] = static_cast<uint8_t>(rgb);
    return r;
}

struct FakePort : LedPort {
    std::array<Record, kLeds> records{record(0x54, 0x000000, 1), record(0x54, 0x000000, 2), record(0x00, 0x00FF00, 3),
                                      record(0x64, 0x123456, 4)};
    std::vector<int> writes;
    int failAfterWrites = INT_MAX;
    std::function<void(int, const Record &)> beforeWrite;
    bool unstable = false;
    int reads = 0;

    Record read(int led) override {
        Record copy = records.at(led);
        if (unstable) copy[1] = static_cast<uint8_t>(reads++);
        return copy;
    }

    void write(int led, const Record &wanted, const Record &original) override {
        (void)writeLedPacket(led, wanted, original);
        if (beforeWrite) beforeWrite(led, wanted);
        if (static_cast<int>(writes.size()) >= failAfterWrites) throw PortError("unplugged");
        writes.push_back(led);
        records.at(led) = wanted;
    }

    // The lights have no business with the keys.
    Record readKey(int) override { throw PortError("a key was read"); }
    void writeKey(int, const Record &, const Record &, const std::optional<KeypadKey> &) override {
        throw PortError("a key was written");
    }
};

const Look kRunning = Looks{}.running, kAttention = Looks{}.attention, kDone = Looks{}.done, kFailed = Looks{}.failed;
const Look kCustom{0, 1, 2, 3}, kOther{2, 9, 8, 7};

bool holds(const std::vector<Look> &looks, Look look) { return std::find(looks.begin(), looks.end(), look) != looks.end(); }

// The message apply() throws, or nothing if it threw no Damaged.
std::string damage(KeypadLights &lights, LedPort &port, std::optional<Look> look) {
    try {
        lights.apply(port, look);
    } catch (const Damaged &e) {
        return e.what();
    }
    return {};
}

std::string hex(const Record &r) {
    std::string out;
    for (uint8_t b : r) {
        out += "0123456789ABCDEF"[b >> 4];
        out += "0123456789ABCDEF"[b & 15];
    }
    return out;
}

// A lighting.json as 0.1.0 wrote it.
std::string oldFile(bool painted, const std::array<Record, kLeds> &records) {
    std::string out = std::string("{\"Painted\":") + (painted ? "true" : "false") + ",\"Records\":[";
    for (int i = 0; i < kLeds; i++) out += std::string(i ? "," : "") + "\"" + hex(records[i]) + "\"";
    return out + "]}";
}

}  // namespace

// Ported from LightingTests.cs.

TEST(Paint_then_idle_returns_the_users_own_lighting_even_if_it_was_solid_green) {
    TempDir dir;
    LightingStore store(dir.path);
    FakePort port;
    const auto own = port.records;
    KeypadLights lights(store);
    lights.apply(port, kDone);
    CHECK(lights.painted());
    lights.apply(port, std::nullopt);
    CHECK(port.records == own);
    CHECK(!lights.painted());
}

TEST(Painted_flag_is_on_disk_before_the_first_write) {
    TempDir dir;
    LightingStore store(dir.path);
    FakePort port;
    // Not only the flag: the record about to be written and its look are on disk too.
    port.beforeWrite = [&](int led, const Record &wanted) {
        const auto saved = LightingStore(dir.path).load();
        REQUIRE(saved.has_value());
        CHECK(saved->painted);
        CHECK(std::find(saved->written[led].begin(), saved->written[led].end(), wanted) != saved->written[led].end());
        CHECK(get(dir.path / L"looks.json").find("00010203") != std::string::npos);
    };
    KeypadLights(store).apply(port, kCustom);
    CHECK(port.writes.size() == 4);
}

TEST(Idle_without_having_painted_writes_nothing) {
    TempDir dir;
    LightingStore store(dir.path);
    FakePort port;
    KeypadLights(store).apply(port, std::nullopt);
    CHECK(port.writes.empty());
}

TEST(A_new_status_keeps_the_captured_original) {
    TempDir dir;
    LightingStore store(dir.path);
    FakePort port;
    const auto own = port.records;
    KeypadLights lights(store);
    lights.apply(port, kRunning);
    lights.apply(port, kAttention);
    lights.apply(port, std::nullopt);
    CHECK(port.records == own);
}

TEST(Lighting_set_by_something_else_while_painted_is_left_alone) {
    TempDir dir;
    LightingStore store(dir.path);
    FakePort port;
    const auto own = port.records;
    KeypadLights lights(store);
    lights.apply(port, kRunning);
    port.records[2] = record(0x04, 0xABCDEF, 9);
    lights.apply(port, kAttention);
    lights.apply(port, std::nullopt);
    CHECK(port.records[2] == record(0x04, 0xABCDEF, 9));
    CHECK(port.records[0] == own[0]);
}

TEST(After_a_crash_the_next_start_restores_from_the_file) {
    TempDir dir;
    FakePort port;
    const auto own = port.records;
    {
        LightingStore store(dir.path);
        KeypadLights(store).apply(port, kFailed);
    }
    LightingStore store(dir.path);
    KeypadLights(store).apply(port, std::nullopt);
    CHECK(port.records == own);
}

TEST(Unplugged_part_way_keeps_the_original_and_recovers) {
    TempDir dir;
    LightingStore store(dir.path);
    FakePort port;
    port.failAfterWrites = 2;
    const auto own = port.records;
    KeypadLights lights(store);
    CHECK_THROWS(lights.apply(port, kRunning), PortError);
    CHECK(lights.painted());
    port.failAfterWrites = INT_MAX;
    lights.apply(port, kRunning);
    lights.apply(port, std::nullopt);
    CHECK(port.records == own);
}

TEST(Unstable_reads_write_nothing) {
    TempDir dir;
    LightingStore store(dir.path);
    FakePort port;
    port.unstable = true;
    CHECK_THROWS(KeypadLights(store).apply(port, kRunning), PortError);
    CHECK(port.writes.empty());
}

TEST(Corrupt_file_with_a_status_colour_showing_writes_nothing) {
    TempDir dir;
    put(dir.path / L"lighting2.json", "{broken");
    LightingStore store(dir.path);
    FakePort port;
    port.records[0] = paint(port.records[0], kAttention);
    KeypadLights lights(store);
    CHECK_THROWS(lights.apply(port, kRunning), Damaged);
    CHECK_THROWS(lights.apply(port, std::nullopt), Damaged);
    CHECK(port.writes.empty());
    CHECK(lights.painted());  // a restore may still be owed
}

TEST(A_locked_file_counts_as_painted_instead_of_throwing) {
    TempDir dir;
    LightingStore store(dir.path);
    KeypadLights lights(store);
    FakePort first;
    lights.apply(first, kRunning);
    HANDLE held = CreateFileW((dir.path / L"lighting2.json").c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    REQUIRE(held != INVALID_HANDLE_VALUE);
    CHECK(lights.painted());
    FakePort port;
    CHECK_THROWS(lights.apply(port, std::nullopt), FileError);
    CHECK_THROWS(lights.apply(port, kRunning), FileError);
    CHECK(port.writes.empty());
    CloseHandle(held);
}

TEST(The_damaged_file_message_names_the_file) {
    TempDir dir;
    put(dir.path / L"lighting2.json", "{broken");
    LightingStore store(dir.path);
    FakePort port;
    port.records[0] = paint(port.records[0], kAttention);
    KeypadLights lights(store);
    CHECK(store.location() == dir.path / L"lighting2.json");
    // Unplugging comes first, so that nothing can be saved between the deleting and the replugging.
    CHECK(damage(lights, port, kRunning) == "Your saved lighting is damaged. Unplug the keypad, delete " +
                                                utf8(store.location().native()) + " and " +
                                                utf8((dir.path / L"looks.json").native()) + ", then plug it in again.");
}

TEST(Corrupt_file_with_ordinary_lighting_is_replaced) {
    TempDir dir;
    put(dir.path / L"lighting2.json", "{broken");
    LightingStore store(dir.path);
    FakePort port;
    port.records[2] = record(0x54, 0x000000, 3);
    KeypadLights lights(store);
    lights.apply(port, kRunning);
    CHECK(lights.painted());
    CHECK(store.load().has_value());
}

// Added for editable colours, the upgrade from 0.1.0 and failing disks.

TEST(changing_a_colour_while_painted_still_restores) {
    TempDir dir;
    LightingStore store(dir.path);
    FakePort port;
    const auto own = port.records;
    KeypadLights lights(store);
    lights.apply(port, kRunning);
    lights.apply(port, kCustom);
    for (int i = 0; i < kLeds; i++) CHECK(port.records[i] == paint(own[i], kCustom));
    lights.apply(port, std::nullopt);
    CHECK(port.records == own);
}

TEST(crash_between_save_and_write_restores_both_colours) {
    TempDir dir;
    FakePort port;
    const auto own = port.records;
    {
        LightingStore store(dir.path);
        KeypadLights lights(store);
        lights.apply(port, kRunning);
        port.writes.clear();
        port.failAfterWrites = 2;
        CHECK_THROWS(lights.apply(port, kCustom), PortError);
    }
    for (int i = 0; i < kLeds; i++) CHECK(port.records[i] == paint(own[i], i < 2 ? kCustom : kRunning));
    port.failAfterWrites = INT_MAX;
    LightingStore store(dir.path);
    KeypadLights(store).apply(port, std::nullopt);
    CHECK(port.records == own);
}

TEST(damaged_file_with_a_custom_colour_showing_writes_nothing) {
    TempDir dir;
    LightingStore store(dir.path);
    FakePort port;
    KeypadLights lights(store);
    lights.apply(port, kCustom);
    put(dir.path / L"lighting2.json", "x");
    port.writes.clear();
    const std::string message = damage(lights, port, kRunning);
    CHECK(message.find(utf8(store.location().native())) != std::string::npos);
    CHECK(port.writes.empty());
}

TEST(a_configured_colour_showing_is_not_trusted) {
    TempDir dir;
    put(dir.path / L"lighting2.json", "x");
    LightingStore store(dir.path);
    FakePort port;
    port.records[1] = paint(port.records[1], kOther);
    KeypadLights lights(store);
    lights.setConfiguredLooks({kCustom, kOther});
    CHECK_THROWS(lights.apply(port, kRunning), Damaged);
    CHECK(port.writes.empty());
}

TEST(records_of_the_wrong_shape_are_damage_not_originals) {
    const std::string good = hex(record(0x54, 0, 1)), four = "[\"" + good + "\",\"" + good + "\",\"" + good + "\",\"" + good + "\"]";
    const std::string none = "[[],[],[],[]]";
    const std::string bad[] = {
        "{\"Painted\":true,\"Records\":[\"" + good + "\"],\"Written\":" + none + "}",
        "{\"Painted\":true,\"Records\":[\"00\",\"00\",\"00\",\"00\"],\"Written\":" + none + "}",
        "{\"Painted\":true,\"Records\":[1,2,3,4],\"Written\":" + none + "}",
        "{\"Painted\":1,\"Records\":" + four + ",\"Written\":" + none + "}",
        "{\"Records\":" + four + ",\"Written\":" + none + "}",
        "{\"Painted\":true,\"Records\":" + four + "}",
        "{\"Painted\":true,\"Records\":" + four + ",\"Written\":[[],[],[]]}",
        "{\"Painted\":true,\"Records\":" + four + ",\"Written\":[[\"zz\"],[],[],[]]}",
        "[]",
    };
    for (const auto &text : bad) {
        TempDir dir;
        put(dir.path / L"lighting2.json", text);
        CHECK_THROWS(LightingStore(dir.path).load(), Damaged);
    }
    TempDir dir;
    put(dir.path / L"lighting2.json", "{\"Painted\":true,\"Records\":" + four + ",\"Written\":" + none + "}");
    const auto saved = LightingStore(dir.path).load();
    REQUIRE(saved.has_value());
    CHECK(saved->originals[3] == record(0x54, 0, 1));
}

TEST(a_painted_0_1_0_file_is_taken_over) {
    TempDir dir;
    FakePort port;
    const auto own = port.records;
    put(dir.path / L"lighting.json", oldFile(true, own));
    for (int i = 0; i < kLeds; i++) port.records[i] = paint(own[i], kRunning);
    LightingStore store(dir.path);
    const auto saved = store.load();
    REQUIRE(saved.has_value());
    CHECK(saved->painted);
    for (int i = 0; i < kLeds; i++)
        CHECK(saved->written[i] == std::vector<Record>{paint(own[i], kRunning), paint(own[i], kAttention),
                                                       paint(own[i], kDone), paint(own[i], kFailed)});
    CHECK(!fs::exists(dir.path / L"lighting.json"));
    CHECK(fs::exists(dir.path / L"lighting2.json"));
    KeypadLights(store).apply(port, std::nullopt);
    CHECK(port.records == own);
}

TEST(a_painted_0_1_0_custom_name_is_never_left_behind) {
    TempDir dir;
    FakePort port;
    const auto own = port.records;
    put(dir.path / L"lighting.json", oldFile(true, own));
    for (int i = 0; i < kLeds; i++) port.records[i] = paint(own[i], kRunning);
    LightingStore store(dir.path);
    KeypadLights lights(store);
    lights.apply(port, kCustom);
    CHECK(!fs::exists(dir.path / L"lighting.json"));
    lights.apply(port, std::nullopt);
    CHECK(!fs::exists(dir.path / L"lighting.json"));
    CHECK(port.records == own);
}

TEST(a_0_1_0_file_left_by_a_crash_in_the_takeover_is_removed) {
    TempDir dir;
    FakePort port;
    LightingStore store(dir.path);
    KeypadLights(store).apply(port, kCustom);
    put(dir.path / L"lighting.json", oldFile(false, port.records));
    const auto saved = store.load();
    REQUIRE(saved.has_value());
    CHECK(saved->painted);  // the new file wins
    CHECK(!fs::exists(dir.path / L"lighting.json"));
}

TEST(damaged_0_1_0_file_with_blue_showing_writes_nothing) {
    TempDir dir;
    put(dir.path / L"lighting.json", "{broken");
    LightingStore store(dir.path);
    CHECK_THROWS(store.load(), Damaged);
    FakePort port;
    port.records[0] = paint(port.records[0], kRunning);
    KeypadLights lights(store);
    CHECK(damage(lights, port, kDone).find(utf8((dir.path / L"lighting.json").native())) != std::string::npos);
    CHECK(port.writes.empty());
    CHECK(lights.painted());
    CHECK(get(dir.path / L"lighting.json") == "{broken");
    CHECK(!fs::exists(dir.path / L"lighting2.json"));
}

TEST(damaged_looks_file_is_not_replaced) {
    TempDir dir;
    const std::string held = "[\"00010203\", \"0209";  // cut short
    put(dir.path / L"looks.json", held);
    LightingStore store(dir.path);
    CHECK(store.everWritten().size() == 4);
    CHECK(get(dir.path / L"looks.json") == held);  // reading alone changes nothing
    store.remember(kOther);
    put(dir.path / L"looks.json", "also damaged");
    store.remember(kOther);
    // Both damaged files are still there, byte for byte.
    std::vector<std::string> kept;
    for (const auto &entry : fs::directory_iterator(dir.path))
        if (entry.path().filename() != L"looks.json") kept.push_back(get(entry.path()));
    CHECK(kept.size() == 2);
    CHECK(std::find(kept.begin(), kept.end(), held) != kept.end());
    CHECK(std::find(kept.begin(), kept.end(), "also damaged") != kept.end());
    const auto looks = store.everWritten();
    CHECK(holds(looks, kRunning) && holds(looks, kAttention) && holds(looks, kDone) && holds(looks, kFailed));
    CHECK(holds(looks, kOther));
}

TEST(damaged_looks_and_lighting_with_a_default_colour_showing_writes_nothing) {
    TempDir dir;
    put(dir.path / L"looks.json", "x");
    put(dir.path / L"lighting2.json", "x");
    LightingStore store(dir.path);
    FakePort port;
    port.records[3] = paint(port.records[3], kFailed);
    KeypadLights lights(store);
    CHECK_THROWS(lights.apply(port, kRunning), Damaged);
    CHECK(port.writes.empty());
    CHECK(get(dir.path / L"looks.json") == "x");
}

TEST(looks_file_starts_with_the_defaults_and_is_only_added_to) {
    TempDir dir;
    LightingStore store(dir.path);
    CHECK(store.everWritten() == std::vector<Look>{kRunning, kAttention, kDone, kFailed});
    store.remember(kCustom);
    store.remember(kOther);
    store.remember(kCustom);
    CHECK(get(dir.path / L"looks.json") ==
          "[\n  \"000000FF\",\n  \"02FF8000\",\n  \"0000FF00\",\n  \"00FF0000\",\n  \"00010203\",\n  \"02090807\"\n]");
}

TEST(damaged_message_names_a_file_in_a_Chinese_named_folder) {
    TempDir dir;
    const fs::path folder = dir.path / L"\u706F\u5149 \u8BBE\u7F6E";
    fs::create_directories(folder);
    put(folder / L"lighting2.json", "x");
    LightingStore store(folder);
    FakePort port;
    port.records[0] = paint(port.records[0], kAttention);
    KeypadLights lights(store);
    CHECK(damage(lights, port, kRunning).find(utf8((folder / L"lighting2.json").native())) != std::string::npos);
}

TEST(unwritable_data_folder_means_no_keypad_write) {
    TempDir dir;
    put(dir.path / L"data", "a file where the folder should be");
    LightingStore store(dir.path / L"data");
    FakePort port;
    KeypadLights lights(store);
    CHECK_THROWS(lights.apply(port, kRunning), FileError);
    CHECK(port.writes.empty());
}

TEST(a_lighting_file_that_cannot_be_replaced_means_no_keypad_write) {
    TempDir dir;
    LightingStore store(dir.path);
    KeypadLights lights(store);
    FakePort port;
    lights.apply(port, kRunning);
    port.writes.clear();
    SetFileAttributesW((dir.path / L"lighting2.json").c_str(), FILE_ATTRIBUTE_READONLY);
    CHECK_THROWS(lights.apply(port, kCustom), FileError);
    CHECK(port.writes.empty());
    SetFileAttributesW((dir.path / L"lighting2.json").c_str(), FILE_ATTRIBUTE_NORMAL);
    CHECK(!fs::exists(dir.path / L"lighting2.json.tmp"));
}

// The state is lost: looks.json shows that lighting was painted, but no file says what was there.

TEST(a_lighting_file_gone_while_painted_writes_nothing) {
    TempDir dir;
    LightingStore store(dir.path);
    FakePort port;
    KeypadLights lights(store);
    lights.apply(port, kRunning);
    fs::remove(dir.path / L"lighting2.json");
    port.writes.clear();
    CHECK(lights.painted());
    CHECK_THROWS(lights.apply(port, kDone), Damaged);
    CHECK_THROWS(lights.apply(port, std::nullopt), Damaged);
    CHECK(port.writes.empty());
    CHECK(!fs::exists(dir.path / L"lighting2.json"));
}

TEST(a_damaged_lighting_file_then_deleted_writes_nothing) {
    TempDir dir;
    LightingStore store(dir.path);
    FakePort port;
    KeypadLights lights(store);
    lights.apply(port, kRunning);
    put(dir.path / L"lighting2.json", "x");
    port.writes.clear();
    CHECK_THROWS(lights.apply(port, kDone), Damaged);
    fs::remove(dir.path / L"lighting2.json");
    CHECK_THROWS(lights.apply(port, kDone), Damaged);
    CHECK(port.writes.empty());
    CHECK(!fs::exists(dir.path / L"lighting2.json"));
}

TEST(damaged_looks_and_lighting_refuse_whatever_the_keys_show) {
    TempDir dir;
    LightingStore store(dir.path);
    FakePort port;
    KeypadLights lights(store);
    lights.apply(port, kCustom);
    put(dir.path / L"looks.json", "x");
    put(dir.path / L"lighting2.json", "x");
    lights.setConfiguredLooks({kOther});
    port.writes.clear();
    CHECK_THROWS(lights.apply(port, kOther), Damaged);
    CHECK_THROWS(lights.apply(port, std::nullopt), Damaged);
    CHECK(port.writes.empty());
}

TEST(a_rebuilt_looks_file_holds_every_look_still_on_the_keypad) {
    TempDir dir;
    LightingStore store(dir.path);
    FakePort port;
    KeypadLights lights(store);
    lights.apply(port, kCustom);
    put(dir.path / L"looks.json", "x");
    lights.setConfiguredLooks({kOther});
    port.writes.clear();
    port.failAfterWrites = 0;
    CHECK_THROWS(lights.apply(port, kOther), PortError);  // the keys still show the first colour
    port.failAfterWrites = INT_MAX;
    CHECK(holds(store.everWritten(), kCustom) && holds(store.everWritten(), kOther));
    put(dir.path / L"lighting2.json", "x");
    CHECK_THROWS(lights.apply(port, kOther), Damaged);
    CHECK(port.writes.empty());
}

TEST(a_taken_over_painted_state_that_is_then_lost_writes_nothing) {
    TempDir dir;
    FakePort port;
    put(dir.path / L"lighting.json", oldFile(true, port.records));
    for (int i = 0; i < kLeds; i++) port.records[i] = paint(port.records[i], kRunning);
    LightingStore store(dir.path);
    REQUIRE(store.load().has_value());
    fs::remove(dir.path / L"lighting2.json");
    CHECK_THROWS(KeypadLights(store).apply(port, kDone), Damaged);
    CHECK(port.writes.empty());
}

TEST(a_painted_0_1_0_file_wins_over_an_unpainted_new_one) {
    TempDir dir;
    LightingStore store(dir.path);
    FakePort port;
    const auto own = port.records;
    KeypadLights lights(store);
    lights.apply(port, kRunning);
    lights.apply(port, std::nullopt);
    put(dir.path / L"lighting.json", oldFile(true, own));  // 0.1.0 ran again and was killed while lit
    for (int i = 0; i < kLeds; i++) port.records[i] = paint(own[i], kRunning);
    CHECK(lights.painted());
    lights.apply(port, std::nullopt);
    CHECK(port.records == own);
    CHECK(!fs::exists(dir.path / L"lighting.json"));
    CHECK(!lights.painted());
}

TEST(damaged_looks_file_stays_in_place_if_it_cannot_be_replaced) {
    TempDir dir;
    put(dir.path / L"looks.json", "held");
    fs::create_directories(dir.path / L"looks.json.tmp");  // the replacement cannot be written
    LightingStore store(dir.path);
    CHECK_THROWS(store.remember(kOther), FileError);
    CHECK_THROWS(store.remember(kOther), FileError);
    CHECK(get(dir.path / L"looks.json") == "held");
    CHECK(get(dir.path / L"looks.json.damaged-1") == "held");
    CHECK(!fs::exists(dir.path / L"looks.json.damaged-2"));  // one copy is enough
}

TEST(a_read_only_0_1_0_file_is_taken_over_and_removed) {
    TempDir dir;
    FakePort port;
    const auto own = port.records;
    put(dir.path / L"lighting.json", oldFile(true, own));
    SetFileAttributesW((dir.path / L"lighting.json").c_str(), FILE_ATTRIBUTE_READONLY);
    for (int i = 0; i < kLeds; i++) port.records[i] = paint(own[i], kRunning);
    LightingStore store(dir.path);
    KeypadLights lights(store);
    lights.apply(port, std::nullopt);
    CHECK(port.records == own);
    CHECK(!fs::exists(dir.path / L"lighting.json"));
    SetFileAttributesW((dir.path / L"lighting.json").c_str(), FILE_ATTRIBUTE_NORMAL);
}

TEST(a_0_1_0_file_that_cannot_be_deleted_allows_a_restore_but_no_painting) {
    TempDir dir;
    FakePort port;
    const auto own = port.records;
    put(dir.path / L"lighting.json", oldFile(true, own));
    for (int i = 0; i < kLeds; i++) port.records[i] = paint(own[i], kRunning);
    // Readable, but not deletable while this is open.
    HANDLE held = CreateFileW((dir.path / L"lighting.json").c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                              OPEN_EXISTING, 0, nullptr);
    REQUIRE(held != INVALID_HANDLE_VALUE);
    LightingStore store(dir.path);
    KeypadLights lights(store);
    lights.apply(port, std::nullopt);
    CHECK(port.records == own);
    port.writes.clear();
    CHECK_THROWS(lights.apply(port, kCustom), FileError);
    lights.apply(port, std::nullopt);
    CHECK(port.writes.empty());
    CloseHandle(held);
    lights.apply(port, kCustom);
    CHECK(!fs::exists(dir.path / L"lighting.json"));
    lights.apply(port, std::nullopt);
    CHECK(port.records == own);
}

TEST(a_restore_that_cannot_be_recorded_is_still_owed) {
    TempDir dir;
    LightingStore store(dir.path);
    FakePort port;
    const auto own = port.records;
    KeypadLights lights(store);
    lights.apply(port, kCustom);
    fs::create_directories(dir.path / L"lighting2.json.tmp");  // the lighting file cannot be written
    CHECK_THROWS(lights.apply(port, std::nullopt), FileError);
    CHECK(port.records == own);
    CHECK(lights.painted());
    fs::remove(dir.path / L"lighting2.json.tmp");
    port.writes.clear();
    lights.apply(port, std::nullopt);
    CHECK(port.writes.empty());
    CHECK(!lights.painted());
}

TEST(a_first_paint_that_cannot_be_saved_writes_nothing_and_can_be_tried_again) {
    TempDir dir;
    LightingStore store(dir.path);
    FakePort port;  // its third key is solid green, one of our looks
    const auto own = port.records;
    KeypadLights lights(store);
    fs::create_directories(dir.path / L"lighting2.json.tmp");  // looks.json can be written, this cannot
    CHECK_THROWS(lights.apply(port, kRunning), FileError);
    CHECK(port.writes.empty());
    CHECK(!lights.painted());
    fs::remove(dir.path / L"lighting2.json.tmp");
    lights.apply(port, kRunning);
    CHECK(port.writes.size() == 4);
    lights.apply(port, std::nullopt);
    CHECK(port.records == own);
}

TEST(a_recheck_with_nothing_new_does_not_rewrite_the_lighting_file) {
    TempDir dir;
    LightingStore store(dir.path);
    KeypadLights lights(store);
    FakePort port;
    const auto own = port.records;
    lights.apply(port, kRunning);
    SetFileAttributesW((dir.path / L"lighting2.json").c_str(), FILE_ATTRIBUTE_READONLY);  // saving would throw
    port.writes.clear();
    lights.apply(port, kRunning);
    CHECK(port.writes.empty());
    port.records[1] = own[1];  // replugged: what goes back on is on disk already
    lights.apply(port, kRunning);
    CHECK(port.writes == std::vector<int>{1});
    SetFileAttributesW((dir.path / L"lighting2.json").c_str(), FILE_ATTRIBUTE_NORMAL);
}

TEST(a_new_record_is_on_disk_before_it_is_written_over_a_painted_state) {
    TempDir dir;
    LightingStore store(dir.path);
    KeypadLights lights(store);
    FakePort port;
    lights.apply(port, kRunning);
    port.writes.clear();
    port.beforeWrite = [&](int led, const Record &wanted) {
        const auto saved = LightingStore(dir.path).load();
        REQUIRE(saved.has_value());
        CHECK(std::find(saved->written[led].begin(), saved->written[led].end(), wanted) != saved->written[led].end());
    };
    lights.apply(port, kCustom);
    CHECK(port.writes.size() == 4);
}
