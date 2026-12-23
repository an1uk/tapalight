// What Windows itself offers.
#include <windows.h>

#include "actions/action.h"

namespace tl::windows {

namespace {

constexpr const wchar_t *kGroup = L"Windows";

void lock(const Call &call) { call.world.lockPc(); }  // Windows ignores a Win+L sent by a program
Chord desktop(const Binding &, bool) { return {{VK_LWIN, 'D'}}; }
Chord dictation(const Binding &, bool) { return {{VK_LWIN, 'H'}}; }

constexpr Action kActions[] = {
    {.id = "win-lock", .name = L"Lock the PC", .group = kGroup, .kind = Kind::Key, .press = lock},
    {.id = "win-desktop", .name = L"Show the desktop", .group = kGroup, .kind = Kind::Key, .keys = desktop,
     .press = sendKeys<desktop>, .caption = L"Desktop"},
    {.id = "win-dictation", .name = L"Windows' own dictation", .group = kGroup, .kind = Kind::Key,
     .keys = dictation, .press = sendKeys<dictation>, .caption = L"Win dictation"},
};

}  // namespace

extern constinit const std::span<const Action> actions{kActions};

}  // namespace tl::windows
