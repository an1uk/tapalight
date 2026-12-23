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

// In the order of the bits in a USB keyboard's report.
constexpr uint16_t kModifiers[] = {VK_LCONTROL, VK_LSHIFT, VK_LMENU, VK_LWIN,
                                   VK_RCONTROL, VK_RSHIFT, VK_RMENU, VK_RWIN};

uint16_t sided(uint16_t key) {
    return key == VK_CONTROL ? VK_LCONTROL : key == VK_SHIFT ? VK_LSHIFT : key == VK_MENU ? VK_LMENU : key;
}

struct Code {
    uint16_t key;  // the virtual key
    uint8_t code;  // USB's
};
// The keys that are the same in every layout. F13 to F18 are left out: the keypad is never to send them.
constexpr Code kCodes[] = {
    {VK_RETURN, 0x28}, {VK_ESCAPE, 0x29}, {VK_BACK, 0x2A}, {VK_TAB, 0x2B}, {VK_SPACE, 0x2C}, {VK_CAPITAL, 0x39},
    {VK_F1, 0x3A}, {VK_F2, 0x3B}, {VK_F3, 0x3C}, {VK_F4, 0x3D}, {VK_F5, 0x3E}, {VK_F6, 0x3F}, {VK_F7, 0x40},
    {VK_F8, 0x41}, {VK_F9, 0x42}, {VK_F10, 0x43}, {VK_F11, 0x44}, {VK_F12, 0x45},
    {VK_SNAPSHOT, 0x46}, {VK_SCROLL, 0x47}, {VK_PAUSE, 0x48}, {VK_INSERT, 0x49}, {VK_HOME, 0x4A}, {VK_PRIOR, 0x4B},
    {VK_DELETE, 0x4C}, {VK_END, 0x4D}, {VK_NEXT, 0x4E}, {VK_RIGHT, 0x4F}, {VK_LEFT, 0x50}, {VK_DOWN, 0x51},
    {VK_UP, 0x52}, {VK_NUMLOCK, 0x53}, {VK_DIVIDE, 0x54}, {VK_MULTIPLY, 0x55}, {VK_SUBTRACT, 0x56}, {VK_ADD, 0x57},
    {VK_NUMPAD1, 0x59}, {VK_NUMPAD2, 0x5A}, {VK_NUMPAD3, 0x5B}, {VK_NUMPAD4, 0x5C}, {VK_NUMPAD5, 0x5D},
    {VK_NUMPAD6, 0x5E}, {VK_NUMPAD7, 0x5F}, {VK_NUMPAD8, 0x60}, {VK_NUMPAD9, 0x61}, {VK_NUMPAD0, 0x62},
    {VK_DECIMAL, 0x63}, {VK_APPS, 0x65},
};
constexpr uint8_t kF19 = 0x6E;
// By the keypad's own codes.
constexpr Code kMediaCodes[] = {{VK_VOLUME_MUTE, 8}, {VK_VOLUME_UP, 10}, {VK_VOLUME_DOWN, 11},
                                {VK_MEDIA_PLAY_PAUSE, 12}, {VK_MEDIA_PREV_TRACK, 14}, {VK_MEDIA_NEXT_TRACK, 15}};

// The keys whose place says nothing of what they type: each row of a keyboard from its first scan code on.
struct Row {
    uint16_t first;
    std::string_view codes;
};
using namespace std::string_view_literals;
constexpr Row kRows[] = {
    {0x02, "\x1E\x1F\x20\x21\x22\x23\x24\x25\x26\x27\x2D\x2E"sv},
    {0x10, "\x14\x1A\x08\x15\x17\x1C\x18\x0C\x12\x13\x2F\x30"sv},
    {0x1E, "\x04\x16\x07\x09\x0A\x0B\x0D\x0E\x0F\x33\x34\x35"sv},
    {0x2B, "\x31\x1D\x1B\x06\x19\x05\x11\x10\x36\x37\x38"sv},
    {0x56, "\x64"sv},  // beside the left Shift
    {0x73, "\x87"sv},  // Japanese and Brazilian keyboards
    {0x7D, "\x89"sv},
};
constexpr uint16_t kLastScanCode = 0x7D;

// The USB code of the key with that scan code, or 0.
uint8_t codeAt(uint16_t scanCode) {
    for (const Row &row : kRows)
        if (scanCode >= row.first && scanCode < row.first + row.codes.size())
            return static_cast<uint8_t>(row.codes[scanCode - row.first]);
    return 0;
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

std::optional<KeypadKey> keypadKey(const Chord &chord, const ScanCodes &scanCodes) {
    for (const Code &media : kMediaCodes)
        if (chord == Chord{{media.key}}) return KeypadKey{kMediaMode, media.code};
    KeypadKey made{kKeyboardMode, 0};
    for (const uint16_t key : chord.keys) {
        if (const auto held = std::ranges::find(kModifiers, sided(key)); held != std::end(kModifiers)) {
            made.value |= static_cast<uint8_t>(1 << (held - std::begin(kModifiers)));
            continue;
        }
        const auto fixed = std::ranges::find(kCodes, key, &Code::key);
        const uint8_t code = fixed != std::end(kCodes) ? fixed->code : codeAt(scanCodes(key));
        if (!code || made.code) return std::nullopt;
        made.code = code;
    }
    if (!made.value && !made.code) return std::nullopt;
    return made;
}

std::vector<uint16_t> virtualKeys(const KeypadKey &key, const std::function<uint16_t(uint16_t)> &keyAt) {
    const auto main = [&]() -> uint16_t {
        if (key.code >= kF19 && key.code < kF19 + kKeys) return static_cast<uint16_t>(VK_F19 + key.code - kF19);
        const auto fixed = std::ranges::find(kCodes, key.code, &Code::code);
        if (fixed != std::end(kCodes)) return fixed->key;
        for (uint16_t scanCode = 1; scanCode <= kLastScanCode; scanCode++)
            if (codeAt(scanCode) == key.code) return keyAt(scanCode);
        return 0;
    };
    std::vector<uint16_t> keys;
    if (key.mode == kMediaMode)
        for (const Code &media : kMediaCodes)
            if (media.code == key.value) keys.push_back(media.key);
    if (key.mode != kKeyboardMode) return keys;
    for (int i = 0; i < 8; i++)
        if (key.value & 1 << i) keys.push_back(kModifiers[i]);
    if (!key.code) return keys;
    keys.push_back(main());
    return keys.back() ? keys : std::vector<uint16_t>{};
}

uint16_t simulatedScanCode(bool french, uint16_t key) {
    const auto in = [key](std::string_view row, uint16_t first) {
        const size_t at = key < 0x80 ? row.find(static_cast<char>(key)) : std::string_view::npos;
        return static_cast<uint16_t>(at == std::string_view::npos ? 0 : first + at);
    };
    if (const uint16_t digit = in("1234567890", 0x02)) return digit;
    if (const uint16_t upper = in(french ? "AZERTYUIOP" : "QWERTYUIOP", 0x10)) return upper;
    if (const uint16_t home = in(french ? "QSDFGHJKLM" : "ASDFGHJKL", 0x1E)) return home;
    return in(french ? "WXCVBN" : "ZXCVBNM", 0x2C);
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
