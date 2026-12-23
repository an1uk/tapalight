// Shortcuts: their text form, and what is refused.
#include <windows.h>

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "check.h"
#include "core/chord.h"

using namespace tl;

namespace {

bool reads(std::string_view text, const std::vector<uint16_t> &keys) { return parseChord(text) == tl::Chord{keys}; }

}  // namespace

TEST(Shortcuts_are_read_from_their_text) {
    CHECK(reads("Ctrl+Shift+D", {VK_CONTROL, VK_SHIFT, 'D'}));
    CHECK(reads("RightCtrl", {VK_RCONTROL}));
    CHECK(reads("Space", {VK_SPACE}));
    CHECK(reads("Win+Shift+S", {VK_LWIN, VK_SHIFT, 'S'}));
    CHECK(reads("Ctrl+Alt+Shift+Win+F12", {VK_CONTROL, VK_MENU, VK_SHIFT, VK_LWIN, VK_F12}));
    CHECK(reads("ctrl + PAGEUP", {VK_CONTROL, VK_PRIOR}));
    CHECK(reads("Esc", {VK_ESCAPE}));
    CHECK(reads("7", {'7'}));
    CHECK(reads("F18", {VK_F18}));
}

TEST(A_shortcut_has_its_modifiers_first) {
    CHECK(reads("D+Ctrl+Shift", {VK_CONTROL, VK_SHIFT, 'D'}));
}

TEST(Unusable_shortcuts_are_refused) {
    for (const char *text : {"", " ", "+", "++", "Ctrl+", "+D", "Ctrl++D", "Hyper+D", "Ctrl+DD", "F0", "F25", "Ctrl D",
                             "Ctrl+Shift+Alt+Win+A+B", "Ctrl+Ctrl+D", "Ctrl+LeftCtrl", "LeftCtrl+RightCtrl",
                             "Shift+RightShift+A", "Win+RightWin", "A+A", "Ctrl+\xC3\xA9"})
        CHECK(!parseChord(text));
    CHECK(!parseChord(std::string_view("D\0", 2)));
}

// Tapalight takes these for itself, so one sent by an action would come straight back to it.
TEST(A_shortcut_cannot_be_one_of_the_neutral_keys) {
    for (const char *text : {"F19", "F20", "F21", "F22", "F23", "F24", "Ctrl+F19"}) CHECK(!parseChord(text));
    CHECK(chordText({{VK_F19}}).empty());
}

TEST(A_shortcut_is_written_as_it_is_read) {
    CHECK(chordText({{VK_CONTROL, VK_SHIFT, 'D'}}) == "Ctrl+Shift+D");
    CHECK(chordText({{VK_RCONTROL}}) == "RightCtrl");
    CHECK(chordText({{VK_LWIN, VK_SHIFT, 'S'}}) == "Win+Shift+S");
    CHECK(chordText({}).empty());
    CHECK(chordText({{VK_CONTROL, 0xFFFF}}).empty());
    int named = 0;
    for (int code = 0; code < 0x100; code++) {
        const tl::Chord chord{{static_cast<uint16_t>(code)}};
        const std::string text = chordText(chord);
        if (text.empty()) continue;
        named++;
        CHECK(parseChord(text) == chord);
    }
    CHECK(named > 100);
}

TEST(ChordRecorder_makes_a_shortcut_of_what_is_pressed) {
    ChordRecorder r;
    CHECK(chordText(r.down(VK_LCONTROL)) == "LeftCtrl");
    CHECK(r.unfinished());
    CHECK(chordText(r.down(VK_RSHIFT)) == "LeftCtrl+RightShift");
    CHECK(chordText(r.down('D')) == "Ctrl+Shift+D");  // either side will do, with another key
    CHECK(!r.unfinished());
    r.up('D');
    r.up(VK_RSHIFT);
    CHECK(chordText(r.down('E')) == "Ctrl+E");
    r.up(VK_LCONTROL);
    CHECK(chordText(r.down(VK_SPACE)) == "Space");
    r.up(VK_SPACE);
    CHECK(chordText(r.down(VK_RWIN)) == "RightWin");
    CHECK(chordText(r.down('S')) == "Win+S");
}

TEST(ChordRecorder_takes_a_modifier_alone_once_it_is_let_go) {
    ChordRecorder r;
    CHECK(chordText(r.down(VK_RCONTROL)) == "RightCtrl");
    r.down(VK_RCONTROL);  // its repeat
    r.down(VK_LCONTROL);  // the same modifier twice is no shortcut
    CHECK(r.unfinished());
    r.up(VK_LCONTROL);
    r.up(VK_RCONTROL);
    CHECK(!r.unfinished());
    r.down(VK_LMENU);
    r.reset();  // the focus has gone, and the release with it
    CHECK(!r.unfinished());
    CHECK(chordText(r.down('A')) == "A");
}

// As one key of the keypad's.

namespace {

std::optional<KeypadKey> onKeypad(std::string_view text, bool french = false) {
    return keypadKey(parseChord(text).value_or(tl::Chord{}),
                     [=](uint16_t key) { return simulatedScanCode(french, key); });
}

KeypadKey keyboard(uint8_t modifiers, uint8_t code = 0) { return {kKeyboardMode, modifiers, code}; }

}  // namespace

TEST(A_shortcut_becomes_modifiers_and_one_key) {
    CHECK(onKeypad("RightCtrl") == keyboard(0x10));
    CHECK(onKeypad("Ctrl") == keyboard(0x01) && onKeypad("LeftCtrl") == keyboard(0x01));
    CHECK(onKeypad("Ctrl+Shift+Alt+Win+A") == keyboard(0x0F, 0x04));
    CHECK(onKeypad("RightCtrl+RightShift+RightAlt+RightWin") == keyboard(0xF0));
    CHECK(onKeypad("Space") == keyboard(0, 0x2C) && onKeypad("Ctrl+Tab") == keyboard(1, 0x2B));
    CHECK(onKeypad("Enter") == keyboard(0, 0x28) && onKeypad("Esc") == keyboard(0, 0x29));
    CHECK(onKeypad("F1") == keyboard(0, 0x3A) && onKeypad("F12") == keyboard(0, 0x45));
    CHECK(onKeypad("1") == keyboard(0, 0x1E) && onKeypad("0") == keyboard(0, 0x27));
    CHECK(onKeypad("Num1") == keyboard(0, 0x59) && onKeypad("Num0") == keyboard(0, 0x62));
    CHECK(onKeypad("Left") == keyboard(0, 0x50) && onKeypad("PrintScreen") == keyboard(0, 0x46));
    CHECK(onKeypad("Win+Shift+S") == keyboard(0x0A, 0x16));
}

TEST(A_media_key_alone_is_one_of_the_keypads_own) {
    const auto media = [](uint16_t key) { return keypadKey({{key}}, [](uint16_t) { return uint16_t{0}; }); };
    const std::pair<uint16_t, uint8_t> all[] = {{VK_VOLUME_MUTE, 8}, {VK_VOLUME_UP, 10}, {VK_VOLUME_DOWN, 11},
        {VK_MEDIA_PLAY_PAUSE, 12}, {VK_MEDIA_PREV_TRACK, 14}, {VK_MEDIA_NEXT_TRACK, 15}};
    for (const auto &[key, code] : all) {
        CHECK(media(key) == KeypadKey{kMediaMode, code});
        CHECK(!keypadKey({{VK_CONTROL, key}}, [](uint16_t) { return uint16_t{0}; }));
        CHECK(virtualKeys({kMediaMode, code}, [](uint16_t) { return uint16_t{0}; }) == std::vector{key});
    }
    CHECK(!media(VK_MEDIA_STOP));
}

TEST(A_shortcut_the_keypad_cannot_send_is_none_of_its_keys) {
    for (const char *text : {"", "A+B", "Ctrl+A+B", "Space+Tab", "F13", "F18", "Ctrl+F13", "Oem8"})
        CHECK(!onKeypad(text));
    CHECK(!keypadKey({{VK_F19}}, [](uint16_t) { return uint16_t{0}; }));
    CHECK(!keypadKey({{'A'}}, [](uint16_t) { return uint16_t{0}; }));       // not in that layout
    CHECK(!keypadKey({{'A'}}, [](uint16_t) { return uint16_t{0xE01D}; }));  // nowhere the keypad can press
    CHECK(keypadKey({{VK_SPACE}}, [](uint16_t) { return uint16_t{0}; }));   // which is where it is in all of them
}

TEST(A_letter_is_where_the_layout_has_it) {
    CHECK(onKeypad("Ctrl+A") == keyboard(1, 0x04) && onKeypad("Ctrl+A", true) == keyboard(1, 0x14));
    CHECK(onKeypad("Ctrl+Z") == keyboard(1, 0x1D) && onKeypad("Ctrl+Z", true) == keyboard(1, 0x1A));
    CHECK(onKeypad("M") == keyboard(0, 0x10) && onKeypad("M", true) == keyboard(0, 0x33));
    CHECK(onKeypad("Ctrl+C") == onKeypad("Ctrl+C", true));
}

TEST(What_Windows_makes_of_a_key_of_the_keypads) {
    int found = 0;
    for (const bool french : {false, true}) {
        const auto keyAt = [=](uint16_t scanCode) {
            uint16_t key = 0x7F;
            while (key && simulatedScanCode(french, key) != scanCode) key--;
            return key;
        };
        for (uint16_t code = 1; code < 0x100; code++) {
            const auto key = keypadKey({{code}}, [=](uint16_t of) { return simulatedScanCode(french, of); });
            if (!key || key->mode != kKeyboardMode || !key->code) continue;
            found++;
            CHECK(virtualKeys(*key, keyAt) == std::vector{code});
        }
        CHECK(virtualKeys(keyboard(0x11, 0x2C), keyAt) ==
              std::vector<uint16_t>{VK_LCONTROL, VK_RCONTROL, VK_SPACE});
        CHECK(virtualKeys(neutralKey(1), keyAt) == std::vector<uint16_t>{VK_F20});
    }
    CHECK(found > 150);
}
