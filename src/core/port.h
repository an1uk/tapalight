// Four LED records on a keypad. Writes are never saved, so replugging restores them.
#pragma once
#include <stdexcept>

#include "core/packets.h"

namespace tl {

// The keypad could not be reached or did not answer.
struct PortError : std::runtime_error {
    using std::runtime_error::runtime_error;
};
// The keypad is a model or firmware this program does not write to.
struct Unsupported : std::runtime_error {
    using std::runtime_error::runtime_error;
};

struct LedPort {
    virtual ~LedPort() = default;
    virtual Record read(int led) = 0;
    // original is the user's own record, which bounds what may be written.
    virtual void write(int led, const Record &record, const Record &original) = 0;
};

// A keypad that exists only in memory, for tests and --simulate.
class SimulatedPort : public LedPort {
public:
    std::array<Record, kLeds> records = [] {
        std::array<Record, kLeds> all{};
        for (int i = 0; i < kLeds; i++) {
            all[i][0] = static_cast<uint8_t>(i + 1);
            all[i][0x10] = 0x54;
        }
        return all;
    }();
    bool failOnce = false;

    Record read(int led) override {
        if (failOnce) {
            failOnce = false;
            throw PortError("stale handle");
        }
        return records.at(led);
    }

    void write(int led, const Record &record, const Record &original) override {
        (void)writeLedPacket(led, record, original);  // same refusal as the real keypad
        records.at(led) = record;
    }
};

}  // namespace tl
