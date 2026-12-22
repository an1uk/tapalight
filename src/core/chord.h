// A keyboard shortcut and its text form, such as "Ctrl+Shift+D", "RightCtrl" or "Win+Shift+S".
#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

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
