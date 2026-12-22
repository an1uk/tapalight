// What the user's own keys and dial send, kept on disk, and the neutral keys lent to them while Tapalight
// runs. Only a record it can recognise as the user's own or its own is ever replaced.
#pragma once
#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>

#include "core/files.h"
#include "core/port.h"

namespace tl {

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

private:
    std::filesystem::path file_;
};

}  // namespace tl
