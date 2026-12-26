// How each status lights the keypad. A look is the mode and colour of a record's first slot.
#pragma once
#include <cstdint>
#include <optional>

#include "core/packets.h"
#include "core/status.h"

namespace tl {

// Mode 00 is static; 02 is breathing at the fastest speed.
constexpr uint8_t kStaticMode = 0x00, kPulseMode = 0x02;
// Feedback about the shortcut. No microphone state is available to Tapalight.
enum class Voice { Off, Ready, Active, Return };
struct DictationCue {
    int key = -1;
    Voice state = Voice::Off;
    bool operator==(const DictationCue &) const = default;
};
// A sweep is a pulse that the lights take in turn: kSweep from left to right, started once and then run by the
// keypad alone; kSweepBack there and back, each pulse sent as its turn comes.
constexpr uint8_t kNoSweep = 0, kSweep = 1, kSweepBack = 2;
// How long a sweeping pulse stays bright and dark, in units of 8 ms: bytes 0x12 and 0x13 of the first slot. Going
// one way the lights repeat by themselves; there and back each waits, dark, to be sent again.
constexpr uint8_t kSweepBright = 5, kSweepDark = 100, kSweepBackDark = 255;

struct Look {
    uint8_t mode, r, g, b;
    uint8_t sweep = kNoSweep;  // anything but kNoSweep goes with kPulseMode
    bool operator==(const Look &) const = default;
};

// What a light shows between its turns of a sweep there and back.
constexpr Look kUnlit{kStaticMode, 0, 0, 0};

// The look without its sweep: what looks.json holds, and what a sweeping light also shows.
constexpr Look plain(Look look) { return {look.mode, look.r, look.g, look.b}; }

struct Looks {
    Look running{0, 0, 0, 255}, attention{2, 255, 128, 0}, done{0, 0, 255, 0}, failed{0, 255, 0, 0};

    // Nothing for Idle: the keypad then shows the user's own lighting.
    std::optional<Look> of(Status status) const;
};

Record paint(const Record &original, Look look);
// True if the first slot holds exactly this look.
bool shows(const Record &record, Look look);

}  // namespace tl
