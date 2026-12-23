// The packet builder, the looks and the simulated keypad. The builder is the only thing that can
// write to the hardware, so what it refuses is tested as closely as what it builds.
#include <cstddef>
#include <initializer_list>
#include <stdexcept>

#include "check.h"
#include "core/looks.h"
#include "core/packets.h"
#include "core/port.h"

using namespace tl;

namespace {

// Made-up record: 16 header bytes, then a first slot with mode 54 and no colour.
Record sample(uint8_t seed) {
    Record r{};
    for (int i = 0; i < 16; i++) r[i] = static_cast<uint8_t>(seed + i);
    r[0x10] = 0x54;
    r[0x12] = r[0x13] = 0x64;
    return r;
}

unsigned word(const Packet &p, int at) { return p[at] | (p[at + 1] << 8); }

uint16_t checksum(const Packet &p) {
    unsigned sum = 0;
    for (int i = 0; i < 64; i += 2)
        if (i != 2) sum += word(p, i);
    return static_cast<uint16_t>(sum);
}

bool slotByte(std::size_t i) { return i == 0x10 || i == 0x11 || i == 0x14 || i == 0x15 || i == 0x16; }

}  // namespace

TEST(Info_request_has_the_expected_bytes_and_checksum) {
    Packet p = readInfoPacket();
    CHECK(p[0] == 0x21 && p[1] == 0x92);
    CHECK(p[4] == 0x04 && p[5] == 0 && p[6] == 0 && p[7] == 0);
    CHECK(checksum(p) == word(p, 2));
}

TEST(Write_packet_refuses_unknown_records_and_other_leds) {
    Record original = sample(1);
    CHECK_THROWS(writeLedPacket(0, Record{}, original), std::invalid_argument);
    CHECK_THROWS(writeLedPacket(4, original, original), std::invalid_argument);
    Record done = paint(original, *Looks{}.of(Status::Done));
    Packet p = writeLedPacket(1, done, original);
    CHECK(p[4] == 0x3C && p[5] == 0 && p[6] == 0x11 && p[7] == 1);
    CHECK(p[0] == 0x21 && p[1] == 0x92);
    CHECK(checksum(p) == word(p, 2));
    for (int i = 0; i < 56; i++) CHECK(p[8 + i] == done[i]);
}

TEST(only_the_first_slot_mode_and_colour_may_differ) {
    Record o = sample(1), ok = paint(o, {2, 9, 8, 7});
    writeLedPacket(0, ok, o);
    writeLedPacket(0, o, o);
    Record mode = ok;
    mode[0x10] = 1;
    CHECK_THROWS(writeLedPacket(0, mode, o), std::invalid_argument);
    Record other = ok;
    other[0] ^= 1;
    CHECK_THROWS(writeLedPacket(0, other, o), std::invalid_argument);
    CHECK_THROWS(writeLedPacket(4, o, o), std::invalid_argument);
}

TEST(every_byte_outside_mode_and_colour_is_protected) {
    Record o = sample(1), ok = paint(o, {0, 9, 8, 7});
    writeLedPacket(3, ok, o);
    for (std::size_t i = 0; i < o.size(); i++) {
        if (slotByte(i)) continue;
        Record changed = ok;
        changed[i] ^= 1;
        CHECK_THROWS(writeLedPacket(0, changed, o), std::invalid_argument);
    }
    Record high = ok;
    high[0x11] = 1;
    CHECK_THROWS(writeLedPacket(0, high, o), std::invalid_argument);
    CHECK_THROWS(writeLedPacket(-1, o, o), std::invalid_argument);
}

TEST(only_static_and_breathing_modes_can_be_written) {
    Record o = sample(1);
    for (int mode = 0; mode < 256; mode++) {
        Record r = paint(o, {static_cast<uint8_t>(mode), 1, 2, 3});
        if (mode == 0 || mode == 2)
            writeLedPacket(0, r, o);
        else
            CHECK_THROWS(writeLedPacket(0, r, o), std::invalid_argument);
    }
}

TEST(read_packets_carry_no_data) {
    for (int led = 0; led < kLeds; led++) {
        Packet p = readLedPacket(led);
        CHECK(p[4] == 0x04 && p[6] == 0x11 && p[7] == led);
        CHECK(checksum(p) == word(p, 2));
        for (int i = 8; i < 64; i++) CHECK(p[i] == 0);
    }
    CHECK_THROWS(readLedPacket(-1), std::invalid_argument);
    CHECK_THROWS(readLedPacket(kLeds), std::invalid_argument);
}

TEST(Reply_must_match_the_request) {
    Packet reply = readLedPacket(2);
    reply[4] = 60;
    REQUIRE(parseReply(reply, 0x11, 2).has_value());
    CHECK(parseReply(reply, 0x11, 2)->second.size() == 56);
    CHECK(!parseReply(reply, 0x11, 1));
    CHECK(!parseReply(reply, 0x00, 2));
    // A Packet is always 64 bytes, so the C# truncated-reply case becomes a length that does not fit.
    for (int length : {0, 3, 61}) {
        Packet bad = reply;
        bad[4] = static_cast<uint8_t>(length);
        CHECK(!parseReply(bad, 0x11, 2));
    }
    Packet broadcast = reply;
    broadcast[1] = 0x93;
    CHECK(!parseReply(broadcast, 0x11, 2));
}

TEST(a_reply_gives_its_status_and_data) {
    Packet reply = readInfoPacket();
    reply[4] = 6;
    reply[5] = 3 << 2;  // status sits above the 10-bit length
    reply[8] = 0xAB;
    reply[9] = 0xCD;
    auto parsed = parseReply(reply, 0x00, 0);
    REQUIRE(parsed.has_value());
    CHECK(parsed->first == 3);
    CHECK(parsed->second == std::vector<uint8_t>{0xAB, 0xCD});
}

TEST(Attention_is_fast_breathing_amber_and_only_the_first_slot_changes) {
    Record original = sample(1);
    Record painted = paint(original, *Looks{}.of(Status::Attention));
    CHECK(painted[0x10] == 0x02);
    CHECK(painted[0x14] == 0xFF && painted[0x15] == 0x80 && painted[0x16] == 0x00);
    for (std::size_t i = 0; i < original.size(); i++)
        if (original[i] != painted[i]) CHECK(slotByte(i));
}

TEST(each_status_has_its_default_look_and_idle_has_none) {
    Looks looks;
    CHECK(looks.of(Status::Running) == Look{0, 0, 0, 255});
    CHECK(looks.of(Status::Attention) == Look{2, 255, 128, 0});
    CHECK(looks.of(Status::Done) == Look{0, 0, 255, 0});
    CHECK(looks.of(Status::Failed) == Look{0, 255, 0, 0});
    CHECK(!looks.of(Status::Idle));
}

TEST(shows_looks_at_the_first_slot_only) {
    Look look{2, 9, 8, 7};
    Record painted = paint(sample(1), look);
    CHECK(shows(painted, look));
    CHECK(!shows(sample(1), look));
    Record elsewhere = painted;
    elsewhere[0x20] ^= 1;
    CHECK(shows(elsewhere, look));
    for (int i : {0x10, 0x11, 0x14, 0x15, 0x16}) {
        Record changed = painted;
        changed[i] ^= 1;
        CHECK(!shows(changed, look));
    }
}

TEST(the_simulated_keypad_behaves_like_the_real_one) {
    SimulatedPort port;
    for (int led = 0; led < kLeds; led++) {
        Record r = port.read(led);
        CHECK(r[0] == led + 1 && r[0x10] == 0x54);
    }
    Record original = port.read(1), painted = paint(original, {0, 1, 2, 3});
    port.write(1, painted, original);
    CHECK(port.read(1) == painted);
    CHECK_THROWS(port.write(1, Record{}, original), std::invalid_argument);
    CHECK(port.read(1) == painted);
    port.failOnce = true;
    CHECK_THROWS(port.read(0), PortError);
    CHECK(port.read(0)[0] == 1);
}

// The literal packets below are what src/Tapalight.Core/Packets.cs produces for the same requests.
TEST(packets_are_byte_for_byte_those_of_the_csharp) {
    CHECK(readInfoPacket() == Packet{0x21, 0x92, 0x25, 0x92, 0x04, 0x00, 0x00, 0x00});
    CHECK(readLedPacket(2) == Packet{0x21, 0x92, 0x36, 0x94, 0x04, 0x00, 0x11, 0x02});
    const Record original = sample(1);
    CHECK(writeLedPacket(1, paint(original, *Looks{}.of(Status::Attention)), original) ==
          Packet{0x21, 0x92, 0x13, 0xC1, 0x3C, 0x00, 0x11, 0x01,                          // header
                 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08,                          // the record
                 0x09, 0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F, 0x10,
                 0x02, 0x00, 0x64, 0x64, 0xFF, 0x80, 0x00, 0x00});
}

// What the left key of the owner's keypad holds: media key 14 on its first layer.
Record leftKey() {
    return {0x01, 0x00, 0x00, 0x00, 0xE2, 0x04, 0x6C, 0x07, 0x08, 0x07, 0x08, 0x07, 0x64, 0x00, 0x00, 0x00,
            0x03, 0x00, 0x00, 0x00, 0x0E, 0x00, 0x00, 0x00, 0x03};
}

TEST(the_key_packets_for_the_left_key_are_byte_for_byte_those_expected) {
    const Record own = leftKey();
    const int left = static_cast<int>(Control::Left);
    CHECK(readKeyPacket(left) == Packet{0x21, 0x92, 0x35, 0x94, 0x04, 0x00, 0x10, 0x02});
    CHECK(writeKeyPacket(left, neutral(left, own), own) ==
          Packet{0x21, 0x92, 0x34, 0x1F, 0x3C, 0x00, 0x10, 0x02,                          // header
                 0x01, 0x00, 0x00, 0x00, 0xE2, 0x04, 0x6C, 0x07,                          // the record
                 0x08, 0x07, 0x08, 0x07, 0x64, 0x00, 0x00, 0x00,
                 0x01, 0x00, 0x00, 0x00, 0x00, 0x70, 0x00, 0x00, 0x03});
    CHECK(writeKeyPacket(left, own, own) ==
          Packet{0x21, 0x92, 0x44, 0xAF, 0x3C, 0x00, 0x10, 0x02,
                 0x01, 0x00, 0x00, 0x00, 0xE2, 0x04, 0x6C, 0x07,
                 0x08, 0x07, 0x08, 0x07, 0x64, 0x00, 0x00, 0x00,
                 0x03, 0x00, 0x00, 0x00, 0x0E, 0x00, 0x00, 0x00, 0x03});
}

TEST(a_neutral_key_changes_the_mode_and_values_of_the_first_layer_only) {
    Record own;
    for (std::size_t i = 0; i < own.size(); i++) own[i] = static_cast<uint8_t>(0x80 + i);
    for (int key = 0; key < kKeys; key++) {
        const Record ours = neutral(key, own);
        for (int i = 0; i < 56; i++) {
            const int expected = i == 16 ? 1 : i == 21 ? 0x6E + key : i == 20 || i == 22 || i == 23 ? 0 : own[i];
            CHECK(ours[i] == expected);
        }
        CHECK(neutral(key, ours) == ours);
        CHECK(parseReply(writeKeyPacket(key, ours, own), 0x10, key).has_value());
    }
}

TEST(a_key_can_only_be_given_its_own_neutral_key_or_its_original) {
    const Record own = leftKey(), ours = neutral(2, own);
    for (std::size_t i = 0; i < own.size(); i++) {  // the modifiers, the other layers and the header among them
        for (int bit = 0; bit < 8; bit++) {
            Record changed = ours, restored = own;
            changed[i] ^= static_cast<uint8_t>(1 << bit);
            restored[i] ^= static_cast<uint8_t>(1 << bit);
            CHECK_THROWS(writeKeyPacket(2, changed, own), std::invalid_argument);
            CHECK_THROWS(writeKeyPacket(2, restored, own), std::invalid_argument);
        }
    }
    for (int key = 0; key < kKeys; key++)
        if (key != 2) CHECK_THROWS(writeKeyPacket(key, ours, own), std::invalid_argument);
    CHECK_THROWS(writeKeyPacket(2, Record{}, own), std::invalid_argument);
}

constexpr KeypadKey kRightCtrl{kKeyboardMode, 0x10};

// The first is what made Claude listen on the owner's keypad on 2026-12-23, and the second what brought its own back.
TEST(the_packet_that_lends_Right_Ctrl_is_byte_for_byte_the_one_that_worked) {
    Record own = leftKey();
    own[4] = 0x4E;
    own[5] = 0x0C;
    own[0x14] = 0x0C;  // the middle key plays and pauses
    const int middle = static_cast<int>(Control::Middle);
    CHECK(writeKeyPacket(middle, lending(kRightCtrl, own), own, kRightCtrl) ==
          Packet{0x21, 0x92, 0xB0, 0xB5, 0x3C, 0x00, 0x10, 0x01,
                 0x01, 0x00, 0x00, 0x00, 0x4E, 0x0C, 0x6C, 0x07,
                 0x08, 0x07, 0x08, 0x07, 0x64, 0x00, 0x00, 0x00,
                 0x01, 0x00, 0x00, 0x00, 0x10, 0x00, 0x00, 0x00, 0x03});
    const Packet back = writeKeyPacket(middle, own, own);
    CHECK(back[2] == 0xAE && back[3] == 0xB5);
}

TEST(a_key_can_only_be_lent_the_key_that_is_named) {
    const Record own = leftKey();
    const KeypadKey copy{kKeyboardMode, 0x01, 0x06};
    const Record ours = lending(copy, own);
    CHECK(parseReply(writeKeyPacket(2, ours, own, copy), 0x10, 2).has_value());
    CHECK(writeKeyPacket(2, own, own, copy) == writeKeyPacket(2, own, own));
    CHECK_THROWS(writeKeyPacket(2, ours, own), std::invalid_argument);
    CHECK_THROWS(writeKeyPacket(2, ours, own, kRightCtrl), std::invalid_argument);
    for (std::size_t i = 0; i < own.size(); i++)
        for (int bit = 0; bit < 8; bit++) {
            Record changed = ours;
            changed[i] ^= static_cast<uint8_t>(1 << bit);
            CHECK_THROWS(writeKeyPacket(2, changed, own, copy), std::invalid_argument);
        }
}

// F13 to F18 are left to the keyboards that have them, and F19 to F24 are each one control's own.
TEST(only_keys_of_a_keyboard_and_the_media_keys_seen_can_be_lent) {
    const Record own = leftKey();
    const auto refused = [&](const KeypadKey &key) {
        try {
            (void)writeKeyPacket(2, lending(key, own), own, key);
            return false;
        } catch (const std::invalid_argument &) {
            return true;
        }
    };
    for (int code = 0; code < 256; code++) {
        const bool sent = (code >= 0x04 && code <= 0x65) || code == 0x70 || code == 0x87 || code == 0x89;
        CHECK(refused({kKeyboardMode, 0, static_cast<uint8_t>(code)}) == !sent);
        const bool media = code == 8 || code == 10 || code == 11 || code == 12 || code == 14 || code == 15;
        CHECK(refused({kMediaMode, static_cast<uint8_t>(code)}) == !media);
        if (code != kKeyboardMode && code != kMediaMode) CHECK(refused({static_cast<uint8_t>(code), 8}));
    }
    CHECK(refused({kMediaMode, 8, 4}));
}

TEST(what_a_record_sends_is_told_by_its_first_layer) {
    const Record own = leftKey();
    CHECK(sends(own, {kMediaMode, 14}) && !sends(own, {kMediaMode, 15}) && !sends(own, {kKeyboardMode, 14}));
    Record changed = lending(kRightCtrl, own);
    CHECK(sends(changed, kRightCtrl) && !sends(changed, {kKeyboardMode, 0x01}));
    changed[0x18] ^= 1;
    CHECK(sends(changed, kRightCtrl));
    changed[0x16] = 4;  // a second key
    CHECK(!sends(changed, kRightCtrl));
    CHECK(sends(neutral(2, own), neutralKey(2)) && !sends(neutral(2, own), neutralKey(1)));
}

TEST(there_are_only_six_keys) {
    const Record own = leftKey();
    for (int key : {-1, kKeys}) {
        CHECK_THROWS(readKeyPacket(key), std::invalid_argument);
        CHECK_THROWS(writeKeyPacket(key, own, own), std::invalid_argument);
        CHECK_THROWS(neutral(key, own), std::invalid_argument);
    }
}

TEST(the_simulated_keys_behave_like_the_real_ones) {
    SimulatedPort port;
    const uint8_t media[kKeys] = {15, 12, 14, 8, 11, 10};
    for (int key = 0; key < kKeys; key++) {
        const Record r = port.readKey(key);
        CHECK(r[16] == 3 && r[20] == media[key]);
    }
    const Record own = port.readKey(2);
    CHECK(own == leftKey());
    port.writeKey(2, neutral(2, own), own, {});
    CHECK(port.readKey(2) == neutral(2, own));
    CHECK_THROWS(port.writeKey(2, Record{}, own, {}), std::invalid_argument);
    CHECK(port.readKey(2) == neutral(2, own));
    port.failOnce = true;
    CHECK_THROWS(port.readKey(0), PortError);
}
