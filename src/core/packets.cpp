#include "core/packets.h"

#include <algorithm>
#include <stdexcept>
#include <string>

namespace tl {
namespace {

constexpr uint8_t kReportId = 0x21, kEcho = 0x92, kInfo = 0x00, kKey = 0x10, kLight = 0x11;
constexpr uint8_t kKeyboard = 0x01, kF19 = 0x6E;  // a key layer's mode, and a USB key code

unsigned word(const Packet &p, int at) { return p[at] | (p[at + 1] << 8); }

void putWord(Packet &p, int at, unsigned value) {
    p[at] = static_cast<uint8_t>(value);
    p[at + 1] = static_cast<uint8_t>(value >> 8);
}

// Kept in this file: every command byte that can reach the keypad is chosen below.
Packet build(uint8_t command, int index, const Record *data) {
    Packet p{};
    p[0] = kReportId;
    p[1] = kEcho;
    putWord(p, 4, 4 + (data ? static_cast<unsigned>(data->size()) : 0));
    p[6] = command;
    p[7] = static_cast<uint8_t>(index);
    if (data) std::copy(data->begin(), data->end(), p.begin() + 8);
    unsigned sum = 0;
    for (int i = 0; i < 64; i += 2) sum += word(p, i);
    putWord(p, 2, sum);
    return p;
}

int checkLed(int led) {
    if (led < 0 || led >= kLeds) throw std::invalid_argument("no LED " + std::to_string(led));
    return led;
}

int checkKey(int key) {
    if (key < 0 || key >= kKeys) throw std::invalid_argument("no key " + std::to_string(key));
    return key;
}

bool writable(const Record &record, const Record &original) {
    if (record == original) return true;  // restoring, whatever mode the user's own lighting uses
    const uint8_t mode = record[0x10];
    if ((mode != 0x00 && mode != 0x02) || record[0x11] != 0) return false;
    Record expected = original;
    for (int i : {0x10, 0x11, 0x14, 0x15, 0x16}) expected[i] = record[i];
    return record == expected;
}

}  // namespace

Packet readInfoPacket() { return build(kInfo, 0, nullptr); }

Packet readLedPacket(int led) { return build(kLight, checkLed(led), nullptr); }

Packet writeLedPacket(int led, const Record &record, const Record &original) {
    if (!writable(record, original)) throw std::invalid_argument("refusing to write an unknown record");
    return build(kLight, checkLed(led), &record);
}

Packet readKeyPacket(int key) { return build(kKey, checkKey(key), nullptr); }

Packet writeKeyPacket(int key, const Record &record, const Record &original) {
    if (record != original && record != neutral(key, original))
        throw std::invalid_argument("refusing to write an unknown record");
    return build(kKey, checkKey(key), &record);
}

Record neutral(int key, const Record &original) {
    Record record = original;
    record[0x10] = kKeyboard;
    record[0x14] = 0;  // no modifiers
    record[0x15] = static_cast<uint8_t>(kF19 + checkKey(key));
    record[0x16] = record[0x17] = 0;
    return record;
}

std::optional<std::pair<int, std::vector<uint8_t>>> parseReply(const Packet &reply, uint8_t command, int index) {
    if (reply[0] != kReportId || reply[1] != kEcho) return std::nullopt;
    const unsigned lengthWord = word(reply, 4);
    const int length = lengthWord & 0x3FF, status = lengthWord >> 10;
    if (reply[6] != command || reply[7] != index || length < 4 || length > 64 - 4) return std::nullopt;
    return std::pair{status, std::vector<uint8_t>(reply.begin() + 8, reply.begin() + 4 + length)};
}

}  // namespace tl
