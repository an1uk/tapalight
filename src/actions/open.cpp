// Opens an app, file, folder or web page of the user's choice.
#include <algorithm>

#include "actions/action.h"

namespace tl::open {

namespace {

// No path or address holds a control character; a NUL would hide what follows it.
void target(const Call &call) {
    const std::string &chosen = call.binding.value;
    const auto control = [](char c) { return static_cast<unsigned char>(c) < 0x20; };
    if (!chosen.empty() && std::ranges::none_of(chosen, control)) call.world.openTarget(chosen);
}

constexpr Action kActions[] = {
    {.id = "open", .name = L"An app, file, folder or web page", .group = L"Open", .kind = Kind::Key,
     .detail = Detail::Target, .press = target},
};

}  // namespace

extern constinit const std::span<const Action> actions{kActions};

}  // namespace tl::open
