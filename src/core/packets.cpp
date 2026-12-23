#include "core/packets.h"

#include <algorithm>
#include <iterator>
#include <stdexcept>
#include <string>

namespace tl {
namespace {

constexpr uint8_t kReportId = 0x21, kEcho = 0x92, kInfo = 0x00, kKey = 0x10, kLight = 0x11;
constexpr uint8_t kF19 = 0x6E;                            // USB key codes
constexpr uint8_t kFirstCode = 0x04, kLastCode = 0x65;    // from A to Menu; F13 comes some way after
constexpr uint8_t kRo = 0x87, kYen = 0x89;                // of Japanese and Brazilian keyboards
constexpr uint8_t kMediaKeys[] = {8, 10, 11, 12, 14, 15};  // those seen in the owner's own assignments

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
    // A pulse may also have the two timings of a sweep, and no others (see looks.h, which this file does not use).
    const bool sweeping = mode == 0x02 && record[0x12] == 5 && (record[0x13] == 100 || record[0x13] == 255);
    if (sweeping) expected[0x12] = record[0x12], expected[0x13] = record[0x13];
    return record == expected;
}

bool known(const KeypadKey &key) {
    if (key.mode == kMediaMode) return !key.code && std::ranges::find(kMediaKeys, key.value) != std::end(kMediaKeys);
    if (key.mode != kKeyboardMode) return false;
    return key.code ? (key.code >= kFirstCode && key.code <= kLastCode) || key.code == kRo || key.code == kYen
                    : key.value != 0;
}

}  // namespace

Packet readInfoPacket() { return build(kInfo, 0, nullptr); }

Packet readLedPacket(int led) { return build(kLight, checkLed(led), nullptr); }

Packet writeLedPacket(int led, const Record &record, const Record &original) {
    if (!writable(record, original)) throw std::invalid_argument("refusing to write an unknown record");
    return build(kLight, checkLed(led), &record);
}

Packet readKeyPacket(int key) { return build(kKey, checkKey(key), nullptr); }

Packet writeKeyPacket(int key, const Record &record, const Record &original, const std::optional<KeypadKey> &lent) {
    if (record != original && record != neutral(key, original) &&
        !(lent && known(*lent) && record == lending(*lent, original)))
        throw std::invalid_argument("refusing to write an unknown record");
    return build(kKey, checkKey(key), &record);
}

KeypadKey neutralKey(int key) { return {kKeyboardMode, 0, static_cast<uint8_t>(kF19 + checkKey(key))}; }

Record lending(const KeypadKey &lent, const Record &original) {
    Record record = original;
    record[0x10] = lent.mode;
    record[0x14] = lent.value;
    record[0x15] = lent.code;
    record[0x16] = record[0x17] = 0;
    return record;
}

Record neutral(int key, const Record &original) { return lending(neutralKey(key), original); }

bool sends(const Record &record, const KeypadKey &key) {
    if (record[0x10] != key.mode || record[0x14] != key.value) return false;
    return key.mode == kMediaMode || (record[0x15] == key.code && !record[0x16] && !record[0x17]);
}

std::optional<std::pair<int, std::vector<uint8_t>>> parseReply(const Packet &reply, uint8_t command, int index) {
    if (reply[0] != kReportId || reply[1] != kEcho) return std::nullopt;
    const unsigned lengthWord = word(reply, 4);
    const int length = lengthWord & 0x3FF, status = lengthWord >> 10;
    if (reply[6] != command || reply[7] != index || length < 4 || length > 64 - 4) return std::nullopt;
    return std::pair{status, std::vector<uint8_t>(reply.begin() + 8, reply.begin() + 4 + length)};
}

}  // namespace tl
