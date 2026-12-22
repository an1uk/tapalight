#include "core/chord.h"

#include <windows.h>

#include <algorithm>
#include <iterator>

namespace tl {
namespace {

struct Name {
    std::string_view text;
    uint16_t key;
};

// Letters, digits and F1 to F18 are worked out instead. A key's first name is the one written.
constexpr Name kNames[] = {
    {"Ctrl", VK_CONTROL}, {"LeftCtrl", VK_LCONTROL}, {"RightCtrl", VK_RCONTROL}, {"Control", VK_CONTROL},
    {"Shift", VK_SHIFT}, {"LeftShift", VK_LSHIFT}, {"RightShift", VK_RSHIFT},
    {"Alt", VK_MENU}, {"LeftAlt", VK_LMENU}, {"RightAlt", VK_RMENU},
    {"Win", VK_LWIN}, {"RightWin", VK_RWIN}, {"LeftWin", VK_LWIN},
    {"Space", VK_SPACE}, {"Tab", VK_TAB}, {"Enter", VK_RETURN}, {"Esc", VK_ESCAPE}, {"Escape", VK_ESCAPE},
    {"Backspace", VK_BACK}, {"Insert", VK_INSERT}, {"Delete", VK_DELETE}, {"Home", VK_HOME}, {"End", VK_END},
    {"PageUp", VK_PRIOR}, {"PageDown", VK_NEXT},
    {"Left", VK_LEFT}, {"Right", VK_RIGHT}, {"Up", VK_UP}, {"Down", VK_DOWN},
    {"PrintScreen", VK_SNAPSHOT}, {"Pause", VK_PAUSE}, {"Menu", VK_APPS},
    {"CapsLock", VK_CAPITAL}, {"NumLock", VK_NUMLOCK}, {"ScrollLock", VK_SCROLL},
    {"Num0", VK_NUMPAD0}, {"Num1", VK_NUMPAD1}, {"Num2", VK_NUMPAD2}, {"Num3", VK_NUMPAD3}, {"Num4", VK_NUMPAD4},
    {"Num5", VK_NUMPAD5}, {"Num6", VK_NUMPAD6}, {"Num7", VK_NUMPAD7}, {"Num8", VK_NUMPAD8}, {"Num9", VK_NUMPAD9},
    {"NumMultiply", VK_MULTIPLY}, {"NumAdd", VK_ADD}, {"NumSubtract", VK_SUBTRACT}, {"NumDecimal", VK_DECIMAL},
    {"NumDivide", VK_DIVIDE},
    {"Plus", VK_OEM_PLUS}, {"Minus", VK_OEM_MINUS}, {"Comma", VK_OEM_COMMA}, {"Period", VK_OEM_PERIOD},
    // What these type depends on the keyboard's language.
    {"Oem1", VK_OEM_1}, {"Oem2", VK_OEM_2}, {"Oem3", VK_OEM_3}, {"Oem4", VK_OEM_4}, {"Oem5", VK_OEM_5},
    {"Oem6", VK_OEM_6}, {"Oem7", VK_OEM_7}, {"Oem8", VK_OEM_8}, {"Oem102", VK_OEM_102},
};
constexpr int kFunctionKeys = 18;  // F19 to F24 are the keypad's
constexpr size_t kMostKeys = 5;    // the four modifiers and one more

char lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + ('a' - 'A')) : c; }

bool same(std::string_view a, std::string_view b) {
    return std::ranges::equal(a, b, [](char x, char y) { return lower(x) == lower(y); });
}

std::string functionKey(int number) { return "F" + std::to_string(number); }

std::optional<uint16_t> keyNamed(std::string_view name) {
    if (name.size() == 1) {
        const char c = lower(name[0]);
        if (c >= 'a' && c <= 'z') return static_cast<uint16_t>('A' + (c - 'a'));
        if (c >= '0' && c <= '9') return static_cast<uint16_t>(c);
    }
    for (int number = 1; number <= kFunctionKeys; number++)
        if (same(name, functionKey(number))) return static_cast<uint16_t>(VK_F1 + number - 1);
    for (const Name &known : kNames)
        if (same(name, known.text)) return known.key;
    return std::nullopt;
}

std::string nameOf(uint16_t key) {
    if ((key >= 'A' && key <= 'Z') || (key >= '0' && key <= '9')) return std::string(1, static_cast<char>(key));
    if (key >= VK_F1 && key < VK_F1 + kFunctionKeys) return functionKey(key - VK_F1 + 1);
    for (const Name &known : kNames)
        if (known.key == key) return std::string(known.text);
    return {};
}

// The same key for a modifier however it is named and on whichever side it is; 0 for any other key.
uint16_t modifier(uint16_t key) {
    switch (key) {
        case VK_CONTROL: case VK_LCONTROL: case VK_RCONTROL: return VK_CONTROL;
        case VK_SHIFT: case VK_LSHIFT: case VK_RSHIFT: return VK_SHIFT;
        case VK_MENU: case VK_LMENU: case VK_RMENU: return VK_MENU;
        case VK_LWIN: case VK_RWIN: return VK_LWIN;
        default: return 0;
    }
}

std::string_view trimmed(std::string_view text) {
    while (text.starts_with(' ')) text.remove_prefix(1);
    while (text.ends_with(' ')) text.remove_suffix(1);
    return text;
}

}  // namespace

std::optional<Chord> parseChord(std::string_view text) {
    Chord chord;
    for (bool more = true; more;) {
        const size_t plus = text.find('+');
        more = plus != std::string_view::npos;
        const auto key = keyNamed(trimmed(text.substr(0, plus)));
        if (!key || chord.keys.size() == kMostKeys) return std::nullopt;
        for (const uint16_t other : chord.keys)
            if (other == *key || (modifier(*key) && modifier(other) == modifier(*key))) return std::nullopt;
        chord.keys.push_back(*key);
        if (more) text.remove_prefix(plus + 1);
    }
    std::ranges::stable_partition(chord.keys, [](uint16_t key) { return modifier(key) != 0; });
    return chord;
}

std::string chordText(const Chord &chord) {
    std::string text;
    for (const uint16_t key : chord.keys) {
        const std::string name = nameOf(key);
        if (name.empty()) return {};
        if (!text.empty()) text += '+';
        text += name;
    }
    return text;
}

const Chord &ChordRecorder::down(uint16_t key) {
    const uint16_t kind = modifier(key);
    if (kind) {
        if (std::ranges::find(held_, kind, modifier) == held_.end()) held_.push_back(key);
        chord_.keys = held_;
    } else {
        chord_.keys.clear();
        for (const uint16_t held : held_) chord_.keys.push_back(modifier(held));
        chord_.keys.push_back(key);
    }
    complete_ = !kind;
    return chord_;
}

void ChordRecorder::up(uint16_t key) { std::erase(held_, key); }

}  // namespace tl
