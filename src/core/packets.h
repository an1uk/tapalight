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

Packet readInfoPacket();
// The LED functions throw std::invalid_argument for an LED that does not exist.
Packet readLedPacket(int led);
// Also throws it unless record is original itself, or original with only the first slot's mode
// (static or breathing) and colour changed.
Packet writeLedPacket(int led, const Record &record, const Record &original);

// The key functions throw std::invalid_argument for a control that does not exist.
Packet readKeyPacket(int key);
// Also throws it unless record is original itself or neutral(key, original).
Packet writeKeyPacket(int key, const Record &record, const Record &original);
// The original with its first layer sending that control's own key out of F19 to F24, without modifiers.
Record neutral(int key, const Record &original);

// Status and data if reply answers this request, else nothing (broadcasts and strays).
std::optional<std::pair<int, std::vector<uint8_t>>> parseReply(const Packet &reply, uint8_t command, int index);

}  // namespace tl
