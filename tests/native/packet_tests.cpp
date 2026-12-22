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
