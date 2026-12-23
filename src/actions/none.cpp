// The control keeps its own function, or does nothing at all.
#include "actions/action.h"

namespace tl::none {

namespace {

void nothing(const Call &) {}

constexpr const wchar_t *kOwn = L"Keep its own function", *kOwnShort = L"Its own", *kNone = L"Nothing";

constexpr Action kActions[] = {
    {.id = "own", .name = kOwn, .group = L"", .kind = Kind::Key, .press = nothing, .caption = kOwnShort},
    {.id = "none", .name = kNone, .group = L"", .kind = Kind::Key, .press = nothing, .caption = kNone},
    {.id = "own", .name = kOwn, .group = L"", .kind = Kind::Turn, .press = nothing, .caption = kOwnShort},
    {.id = "none", .name = kNone, .group = L"", .kind = Kind::Turn, .press = nothing, .caption = kNone},
};

}  // namespace

extern constinit const std::span<const Action> actions{kActions};

}  // namespace tl::none
