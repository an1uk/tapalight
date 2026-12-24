// What the hook program needs to know about a tool. Data only: the hook includes this, so it must not
// pull in tool.h or any settings code. The fuzz target, which is built on Linux, includes it too.
#pragma once
#include <span>
#include <string_view>

namespace tl {

struct HookTool {
    std::string_view id;  // "claude": the hook's argument, and the "app" of its messages
    std::span<const std::string_view> extraNames, extraIds;  // fields to forward beyond the usual ones
    bool wholeSession = false;  // its session id is needed whole, for a link; other ids are always cut
};

}  // namespace tl
