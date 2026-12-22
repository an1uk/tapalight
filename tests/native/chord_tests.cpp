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
