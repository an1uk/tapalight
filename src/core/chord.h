// A keyboard shortcut and its text form, such as "Ctrl+Shift+D", "RightCtrl" or "Win+Shift+S".
#pragma once
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/packets.h"

namespace tl {

struct Chord {
    std::vector<uint16_t> keys;  // virtual-key codes, modifiers first
    bool operator==(const Chord &) const = default;
};

// Nothing if the text is not one to five known keys, or names a key or modifier twice. F19 to F24 are not
// known: Tapalight takes those for itself, so one it sent would come back to it.
std::optional<Chord> parseChord(std::string_view text);
// The form parseChord reads. Empty if there is no key, or one that has no name.
std::string chordText(const Chord &chord);

// A keyboard layout, as the scan code of each virtual key; 0 for one it does not have.
using ScanCodes = std::function<uint16_t(uint16_t key)>;
// The same as one key of the keypad's, which knows positions on a keyboard and no letters. Nothing if it cannot send
// it: more than one key besides the modifiers, or one without a USB code.
std::optional<KeypadKey> keypadKey(const Chord &chord, const ScanCodes &scanCodes);
// The virtual keys that Windows makes of it, each modifier with its side. keyAt gives the one at a scan code.
std::vector<uint16_t> virtualKeys(const KeypadKey &key, const std::function<uint16_t(uint16_t scanCode)> &keyAt);
// The letters and digits of a pretend layout, English or French, for the tests and --simulate.
uint16_t simulatedScanCode(bool french, uint16_t key);

// Makes a shortcut of the keys pressed in the settings window. Keys are virtual-key codes, those of modifiers with
// their side (VK_RCONTROL). A modifier alone keeps its side; with another key either side will do.
class ChordRecorder {
public:
    const Chord &down(uint16_t key);  // the shortcut so far
    void up(uint16_t key);
    // Only modifiers are down, so more may come.
    bool unfinished() const { return !held_.empty() && !complete_; }
    void reset() { *this = {}; }

private:
    std::vector<uint16_t> held_;  // modifiers
    Chord chord_;
    bool complete_ = false;
};

}  // namespace tl
