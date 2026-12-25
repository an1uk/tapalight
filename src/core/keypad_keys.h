// What the user's own keys and dial send, kept on disk, and the keys lent to them while Tapalight runs. Only a record
// it can recognise as the user's own or its own is ever replaced.
#pragma once
#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "core/files.h"
#include "core/port.h"

namespace tl {

// In the keypad's own order, as told to the user.
inline constexpr const char *kControlNames[kKeys] = {"right key",  "middle key", "left key",
                                                     "dial press", "dial left",  "dial right"};

struct KeyWish {
    // All that the control is to be lent as the app in front and the keyboard layout change. None: it keeps its own
    // function.
    std::vector<KeypadKey> keys;
    KeypadKey now{};        // the one of them for the app in front
    bool realOnly = false;  // which hears no key that a program sends
    bool shown = false;     // it is only to be seen: the neutral key, unless its own record does what is wished
    bool operator==(const KeyWish &) const = default;
};
using KeyWishes = std::array<KeyWish, kKeys>;
bool anyWish(const KeyWishes &wishes);

class KeypadKeys {
public:
    explicit KeypadKeys(std::filesystem::path folder);  // keeps keys.json there

    // Whether our keys may be on the keypad. True also if the file cannot be read or is damaged.
    bool owed();
    // Lends the wished controls their keys and gives every other one its own back. Returns, as bits by control,
    // those that send their neutral key, now or as another app comes to the front. Unless everything is set, a
    // control that has what it is to have, as far as is known, is not looked at. Throws PortError, FileError or
    // Damaged.
    unsigned apply(LedPort &port, const KeyWishes &wishes, bool everything = true);
    // What that control sent for Tapalight when it was last looked at, if anything.
    const std::optional<KeypadKey> &lent(int key) const { return lent_[key]; }
    void forgetLent() { lent_ = {}; }  // the keypad has gone, and all that was lent with it
    // Of those, the ones that the last apply() took away or found gone, also if it then threw.
    const std::vector<KeypadKey> &replaced() const { return replaced_; }
    // What the user should know after the last apply(), though it did not fail.
    const std::optional<std::string> &notice() const { return notice_; }
    // Whether the first whole look at the keypad found a control sending its neutral key in place of the user's
    // own: an earlier run lent it and did not take it back. Stays so for as long as this runs.
    bool foundLeft() const { return left_; }

private:
    std::filesystem::path file_;
    std::optional<std::string> notice_, setAside_;      // the second once a damaged file was, for as long as this runs
    std::array<std::optional<Record>, kKeys> misread_;  // what a write of ours that went wrong left there
    std::array<std::optional<Record>, kKeys> given_;    // what is known to be there
    std::array<std::optional<Record>, kKeys> theirs_;   // what someone else put there, even if it looks like ours
    std::array<std::optional<KeypadKey>, kKeys> lent_;
    std::vector<KeypadKey> replaced_;
    bool looked_ = false, left_ = false;  // every control was read once; what foundLeft() says
};

}  // namespace tl
