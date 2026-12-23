// The only packets this program can build: read device info, read an LED or a key, or write an LED or key
// record derived from that keypad's own. There is deliberately no save command and no general builder.
#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

namespace tl {

using Record = std::array<uint8_t, 56>;
using Packet = std::array<uint8_t, 64>;
constexpr int kLeds = 4;
constexpr int kKeys = 6;
enum class Control { Right, Middle, Left, Press, TurnLeft, TurnRight };  // the keypad's own numbers, 0 to 5

// A key that the keypad can send by itself, as the first layer of a record has it.
struct KeypadKey {
    uint8_t mode;      // kKeyboardMode or kMediaMode
    uint8_t value;     // the modifiers, or the media key
    uint8_t code = 0;  // the USB code of the key that goes with the modifiers, or 0
    bool operator==(const KeypadKey &) const = default;
};
constexpr uint8_t kKeyboardMode = 0x01, kMediaMode = 0x03;

Packet readInfoPacket();
// The LED functions throw std::invalid_argument for an LED that does not exist.
Packet readLedPacket(int led);
// Also throws it unless record is original itself, or original with only the first slot's mode
// (static or breathing) and colour changed, and for breathing the two timings of a sweep.
Packet writeLedPacket(int led, const Record &record, const Record &original);

// The key functions throw std::invalid_argument for a control that does not exist.
Packet readKeyPacket(int key);
// Also throws it unless record is original itself, neutral(key, original), or original with the key now lent to
// that control, which must be one the keypad is known to send.
Packet writeKeyPacket(int key, const Record &record, const Record &original,
                      const std::optional<KeypadKey> &lent = std::nullopt);
// That control's own key out of F19 to F24, without modifiers.
KeypadKey neutralKey(int key);
// The original with its first layer sending that key, or the control's neutral one.
Record lending(const KeypadKey &lent, const Record &original);
Record neutral(int key, const Record &original);
bool sends(const Record &record, const KeypadKey &key);  // whether its first layer does

// Status and data if reply answers this request, else nothing (broadcasts and strays).
std::optional<std::pair<int, std::vector<uint8_t>>> parseReply(const Packet &reply, uint8_t command, int index);

}  // namespace tl
