// What the user's own keys and dial send, kept on disk, and the neutral keys lent to them while Tapalight
// runs. Only a record it can recognise as the user's own or its own is ever replaced.
#pragma once
#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>

#include "core/files.h"
#include "core/port.h"

namespace tl {

// In the keypad's own order, as told to the user.
inline constexpr const char *kControlNames[kKeys] = {"right key",  "middle key", "left key",
                                                     "dial press", "dial left",  "dial right"};

struct KeyWish {
    bool take = false;             // the control has an action
    std::optional<uint8_t> media;  // what the action sends, if a media key
};
using KeyWishes = std::array<KeyWish, kKeys>;

class KeypadKeys {
public:
    explicit KeypadKeys(std::filesystem::path folder);  // keeps keys.json there

    // Whether our keys may be on the keypad. True also if the file cannot be read or is damaged.
    bool owed();
    // Gives the wished controls their neutral keys and every other one its own back. Returns, as bits by
    // control, those that now send their neutral key. Throws PortError, FileError or Damaged.
    unsigned apply(LedPort &port, const KeyWishes &wishes);
    // What the user should know after the last apply(), though it did not fail.
    const std::optional<std::string> &notice() const { return notice_; }

private:
    std::filesystem::path file_;
    std::optional<std::string> notice_;
    std::array<std::optional<Record>, kKeys> misread_;  // what a write of ours that went wrong left there
};

}  // namespace tl
