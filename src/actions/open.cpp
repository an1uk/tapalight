// Opens an app, file, folder or web page of the user's choice.
#include <algorithm>

#include "actions/action.h"
#include "core/text.h"

namespace tl::open {

namespace {

void target(const Call &call) {
    const std::string &chosen = call.binding.value;
    if (chosen.empty() || (safeTarget(chosen) && call.world.openTarget(chosen))) return;
    call.memory.problem = "What you chose to open could not be opened.";
}

constexpr Action kActions[] = {
    {.id = "open", .name = L"An app, file, folder or web page", .group = L"Open", .kind = Kind::Key,
     .detail = Detail::Target, .press = target, .caption = L"Open"},
};

}  // namespace

extern constinit const std::span<const Action> actions{kActions};

}  // namespace tl::open

namespace tl {

bool safeTarget(std::string_view target) {
    // No path or address holds these; a NUL would hide what follows it.
    if (std::ranges::any_of(target, [](char c) { return static_cast<unsigned char>(c) < 0x20 || c == '"'; }))
        return false;
    try {
        (void)wide(target);
    } catch (const std::exception &) {
        return false;
    }
    std::string lower(target);
    for (char &c : lower)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + ('a' - 'A'));
    for (const std::string_view web : {"http://", "https://"})
        if (lower.starts_with(web)) return lower.size() > web.size();
    const auto slash = [](char c) { return c == '\\' || c == '/'; };
    if (lower.size() < 3) return false;
    if (lower[0] >= 'a' && lower[0] <= 'z') return lower[1] == ':' && slash(lower[2]);
    // A share. \\.\ and \\?\ lead to devices.
    return slash(lower[0]) && slash(lower[1]) && !slash(lower[2]) && lower[2] != '.' && lower[2] != '?';
}

}  // namespace tl
