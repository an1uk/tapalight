// The LED and key records on a keypad. Writes are never saved, so replugging restores them.
#pragma once
#include <algorithm>
#include <iterator>
#include <stdexcept>

#include "core/packets.h"

namespace tl {

// The keypad could not be reached or did not answer.
struct PortError : std::runtime_error {
    using std::runtime_error::runtime_error;
};
// There is no keypad.
struct Absent : PortError {
    using PortError::PortError;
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
    // The same for what a key or the dial sends.
    virtual Record readKey(int key) = 0;
    // lent is the key it is to send in place of the user's own, if it is not the neutral one.
    virtual void writeKey(int key, const Record &record, const Record &original,
                          const std::optional<KeypadKey> &lent) = 0;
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
    // Records like those read from a KB1: media keys on the first layer.
    std::array<Record, kKeys> keys = [] {
        constexpr uint8_t kHeader[16] = {0x01, 0, 0, 0, 0xE2, 0x04, 0x6C, 0x07, 0x08, 0x07, 0x08, 0x07, 0x64};
        constexpr uint8_t kMedia[kKeys] = {15, 12, 14, 8, 11, 10};
        std::array<Record, kKeys> all{};
        for (int i = 0; i < kKeys; i++) {
            std::copy(std::begin(kHeader), std::end(kHeader), all[i].begin());
            all[i][0x10] = all[i][0x18] = 0x03;
            all[i][0x14] = kMedia[i];
        }
        return all;
    }();
    bool failOnce = false;

    Record read(int led) override {
        failIfAsked();
        return records.at(led);
    }

    void write(int led, const Record &record, const Record &original) override {
        (void)writeLedPacket(led, record, original);  // same refusal as the real keypad
        records.at(led) = record;
    }

    Record readKey(int key) override {
        failIfAsked();
        return keys.at(key);
    }

    void writeKey(int key, const Record &record, const Record &original,
                  const std::optional<KeypadKey> &lent) override {
        (void)writeKeyPacket(key, record, original, lent);
        keys.at(key) = record;
    }

private:
    void failIfAsked() {
        if (!failOnce) return;
        failOnce = false;
        throw PortError("stale handle");
    }
};

}  // namespace tl
