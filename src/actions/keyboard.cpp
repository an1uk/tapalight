// Shortcuts, ready made or the user's own, and the mouse wheel.
#include <windows.h>

#include "actions/action.h"

namespace tl::keyboard {

namespace {

constexpr const wchar_t *kGroup = L"Keyboard";

// Sends nothing if the text is no shortcut.
void tapText(const Call &call, const std::string &text) {
    if (const auto chord = parseChord(text)) tap(call.world, *chord);
}

void shortcut(const Call &call) { tapText(call, call.binding.value); }
void copy(const Call &call) { tap(call.world, {{VK_CONTROL, 'C'}}); }
void paste(const Call &call) { tap(call.world, {{VK_CONTROL, 'V'}}); }
void undo(const Call &call) { tap(call.world, {{VK_CONTROL, 'Z'}}); }
void screenshot(const Call &call) { tap(call.world, {{VK_LWIN, VK_SHIFT, 'S'}}); }
void enter(const Call &call) { tap(call.world, {{VK_RETURN}}); }

void scroll(const Call &call) { call.world.wheel(call.right ? -1 : 1, false); }  // right is down
void zoom(const Call &call) { call.world.wheel(call.right ? 1 : -1, true); }     // right is in
void tabs(const Call &call) {
    tap(call.world, call.right ? tl::Chord{{VK_CONTROL, VK_TAB}} : tl::Chord{{VK_CONTROL, VK_SHIFT, VK_TAB}});
}
void undoRedo(const Call &call) { tap(call.world, {{VK_CONTROL, static_cast<uint16_t>(call.right ? 'Y' : 'Z')}}); }
void shortcuts(const Call &call) { tapText(call, call.right ? call.binding.value2 : call.binding.value); }

constexpr Action kActions[] = {
    {.id = "shortcut", .name = L"A shortcut of your own", .group = kGroup, .kind = Kind::Key,
     .detail = Detail::Shortcut, .press = shortcut},
    {.id = "copy", .name = L"Copy", .group = kGroup, .kind = Kind::Key, .press = copy},
    {.id = "paste", .name = L"Paste", .group = kGroup, .kind = Kind::Key, .press = paste},
    {.id = "undo", .name = L"Undo", .group = kGroup, .kind = Kind::Key, .press = undo},
    {.id = "screenshot", .name = L"Screenshot", .group = kGroup, .kind = Kind::Key, .press = screenshot},
    {.id = "enter", .name = L"Enter", .group = kGroup, .kind = Kind::Key, .press = enter,
     .warning = L"Enter can approve something you have not read."},
    {.id = "scroll", .name = L"Scroll", .group = kGroup, .kind = Kind::Turn, .press = scroll},
    {.id = "zoom", .name = L"Zoom", .group = kGroup, .kind = Kind::Turn, .press = zoom},
    {.id = "tabs", .name = L"Switch tabs", .group = kGroup, .kind = Kind::Turn, .press = tabs},
    {.id = "undo-redo", .name = L"Undo and redo", .group = kGroup, .kind = Kind::Turn, .press = undoRedo},
    {.id = "shortcuts", .name = L"Two shortcuts of your own", .group = kGroup, .kind = Kind::Turn,
     .detail = Detail::TwoShortcuts, .press = shortcuts},
};

}  // namespace

extern constinit const std::span<const Action> actions{kActions};

}  // namespace tl::keyboard
