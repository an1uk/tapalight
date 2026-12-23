// How each status lights the keypad. A look is the mode and colour of a record's first slot.
#pragma once
#include <cstdint>
#include <optional>

#include "core/packets.h"
#include "core/status.h"

namespace tl {

// Mode 00 is static; 02 is breathing at the fastest speed.
struct Look {
    uint8_t mode, r, g, b;
    bool operator==(const Look &) const = default;
};

struct Looks {
    Look running{0, 0, 0, 255}, attention{2, 255, 128, 0}, done{0, 0, 255, 0}, failed{0, 255, 0, 0};

    // Nothing for Idle: the keypad then shows the user's own lighting.
    std::optional<Look> of(Status status) const;
};

Record paint(const Record &original, Look look);
// True if the first slot holds exactly this look.
bool shows(const Record &record, Look look);

}  // namespace tl
