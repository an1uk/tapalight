// Keeps the keypad's keys as wished, reconnecting as needed. Not thread safe: whoever owns it owns its
// connection to the keypad.
#pragma once
#include <memory>
#include <optional>
#include <string>

#include "core/controller.h"
#include "core/keypad_keys.h"

namespace tl {

// What Windows shows of the keys, whichever keyboard they are on.
struct Keyboard {
    virtual ~Keyboard() = default;
    virtual bool down(const KeypadKey &key) = 0;   // with all of its modifiers
    virtual void letGo(const KeypadKey &key) = 0;  // of what is still down of it; never presses anything
};

class KeyKeeper {
public:
    KeyKeeper(std::filesystem::path folder, Connect connect, std::shared_ptr<Keyboard> keyboard);

    // Lends the wished controls their keys and gives every other one its own back. With no wish, and nothing lent
    // before, it does not open the keypad. False if it failed; it can be asked again. A lent key that is taken away,
    // or gone with the keypad, and that Windows still shows as down is let go of. For everything see KeypadKeys.
    bool keep(const KeyWishes &wishes, bool everything = true);
    bool changes(const KeyWishes &wishes) const { return wishes != wishes_; }  // from those of the last keep()
    // Whether it is better to ask again soon than to keep(wishes) now: a key that this would take away is down, and
    // has not yet been waited for long enough. That it is up proves nothing, as a program may have let go of it.
    bool shouldWait(const KeyWishes &wishes, double now);
    bool waiting() const { return waitingSince_.has_value(); }
    void waitNoMore() { waitingSince_.reset(); }  // what was wished for is no longer
    bool failed() const { return failed_; }       // at the last keep()
    // The controls, as bits, whose neutral key is Tapalight's to hear since the last keep(). None after a failure.
    unsigned taken() const { return taken_; }
    // Why it failed, or else what keeps one control from its action.
    std::optional<std::string> problem() const { return problem_; }

private:
    void letGo(const std::vector<KeypadKey> &keys);

    KeypadKeys keys_;
    Connect connect_;
    std::shared_ptr<Keyboard> keyboard_;
    KeyWishes wishes_;
    std::optional<double> waitingSince_;
    bool failed_ = false;
    std::unique_ptr<LedPort> port_;
    unsigned taken_ = 0;
    std::optional<std::string> problem_;
};

}  // namespace tl
