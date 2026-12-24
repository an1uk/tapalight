// Shortcuts, ready made or the user's own, and the mouse wheel.
#include <windows.h>

#include "actions/action.h"

namespace tl::keyboard {

namespace {

constexpr const wchar_t *kGroup = L"Keyboard";

// None if the text is no shortcut.
Chord chordOf(const std::string &text) { return parseChord(text).value_or(Chord{}); }

Chord shortcut(const Binding &binding, bool) { return chordOf(binding.value); }
Chord copy(const Binding &, bool) { return {{VK_CONTROL, 'C'}}; }
Chord paste(const Binding &, bool) { return {{VK_CONTROL, 'V'}}; }
Chord undo(const Binding &, bool) { return {{VK_CONTROL, 'Z'}}; }
Chord screenshot(const Binding &, bool) { return {{VK_LWIN, VK_SHIFT, 'S'}}; }
Chord enter(const Binding &, bool) { return {{VK_RETURN}}; }

// Three to a click of the dial: with one it was hard to see on a real keypad that anything moved. Right is down.
constexpr int kScroll = 3;
void scroll(const Call &call) { call.world.wheel(call.right ? -kScroll : kScroll, false); }
void zoom(const Call &call) { call.world.wheel(call.right ? 1 : -1, true); }     // right is in
Chord tabs(const Binding &, bool right) {
    return right ? Chord{{VK_CONTROL, VK_TAB}} : Chord{{VK_CONTROL, VK_SHIFT, VK_TAB}};
}
Chord undoRedo(const Binding &, bool right) { return {{VK_CONTROL, static_cast<uint16_t>(right ? 'Y' : 'Z')}}; }
Chord shortcuts(const Binding &binding, bool right) { return chordOf(right ? binding.value2 : binding.value); }

constexpr Action kActions[] = {
    {.id = "shortcut", .name = L"A shortcut of your own", .group = kGroup, .kind = Kind::Key,
     .detail = Detail::Shortcut, .keys = shortcut, .press = sendKeys<shortcut>, .caption = L"Shortcut"},
    {.id = "copy", .name = L"Copy", .group = kGroup, .kind = Kind::Key, .keys = copy, .press = sendKeys<copy>},
    {.id = "paste", .name = L"Paste", .group = kGroup, .kind = Kind::Key, .keys = paste, .press = sendKeys<paste>},
    {.id = "undo", .name = L"Undo", .group = kGroup, .kind = Kind::Key, .keys = undo, .press = sendKeys<undo>},
    {.id = "screenshot", .name = L"Screenshot", .group = kGroup, .kind = Kind::Key, .keys = screenshot,
     .press = sendKeys<screenshot>},
    {.id = "enter", .name = L"Enter", .group = kGroup, .kind = Kind::Key, .keys = enter, .press = sendKeys<enter>,
     .warning = L"Enter can approve something you have not read."},
    {.id = "scroll", .name = L"Scroll", .group = kGroup, .kind = Kind::Turn, .press = scroll, .caption = L"Scroll",
     .common = 1},
    {.id = "zoom", .name = L"Zoom", .group = kGroup, .kind = Kind::Turn, .press = zoom},
    {.id = "tabs", .name = L"Switch tabs", .group = kGroup, .kind = Kind::Turn, .keys = tabs, .press = sendKeys<tabs>},
    {.id = "undo-redo", .name = L"Undo and redo", .group = kGroup, .kind = Kind::Turn, .keys = undoRedo,
     .press = sendKeys<undoRedo>},
    {.id = "shortcuts", .name = L"Two shortcuts of your own", .group = kGroup, .kind = Kind::Turn,
     .detail = Detail::TwoShortcuts, .keys = shortcuts, .press = sendKeys<shortcuts>, .caption = L"Shortcuts"},
};

}  // namespace

extern constinit const std::span<const Action> actions{kActions};

}  // namespace tl::keyboard
