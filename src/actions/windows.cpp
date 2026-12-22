// What Windows itself offers.
#include <windows.h>

#include "actions/action.h"

namespace tl::windows {

namespace {

constexpr const wchar_t *kGroup = L"Windows";

void lock(const Call &call) { call.world.lockPc(); }  // Windows ignores a Win+L sent by a program
void desktop(const Call &call) { tap(call.world, {{VK_LWIN, 'D'}}); }
void dictation(const Call &call) { tap(call.world, {{VK_LWIN, 'H'}}); }

constexpr Action kActions[] = {
    {.id = "win-lock", .name = L"Lock the PC", .group = kGroup, .kind = Kind::Key, .press = lock},
    {.id = "win-desktop", .name = L"Show the desktop", .group = kGroup, .kind = Kind::Key, .press = desktop},
    {.id = "win-dictation", .name = L"Windows' own dictation", .group = kGroup, .kind = Kind::Key,
     .press = dictation},
};

}  // namespace

extern constinit const std::span<const Action> actions{kActions};

}  // namespace tl::windows
