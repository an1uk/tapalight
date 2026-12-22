// Shortcuts: their text form, and what is refused.
#include <windows.h>

#include <string>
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
