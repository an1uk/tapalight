// Keeps the keypad's keys as wished, reconnecting as needed. Not thread safe: whoever owns it owns its
// connection to the keypad.
#pragma once
#include <memory>
#include <optional>
#include <string>

#include "core/controller.h"
#include "core/keypad_keys.h"

namespace tl {

class KeyKeeper {
public:
    KeyKeeper(std::filesystem::path folder, Connect connect);

    // Lends the wished controls their neutral keys and gives every other one its own back. With no wish,
    // and nothing lent before, it does not open the keypad. False if it failed; it can be asked again.
    bool keep(const KeyWishes &wishes);
    // The controls, as bits, that send their neutral key since the last keep(). None after a failure.
    unsigned taken() const { return taken_; }
    // Why it failed, or else what keeps one control from its action.
    std::optional<std::string> problem() const { return problem_; }

private:
    KeypadKeys keys_;
    Connect connect_;
    std::unique_ptr<LedPort> port_;
    unsigned taken_ = 0;
    std::optional<std::string> problem_;
};

}  // namespace tl
