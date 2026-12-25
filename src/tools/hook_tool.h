// What the hook program needs to know about a tool. Data only: the hook includes this, so it must not
// pull in tool.h or any settings code. The shared fuzz target (fuzz/fuzz_parsers.cpp), which is built on Linux,
// includes it too.
#pragma once
#include <span>
#include <string_view>

namespace tl {

struct HookTool {
    std::string_view id;  // "claude": the hook's argument, and the "app" of its messages
    std::span<const std::string_view> extraNames, extraIds;  // fields to forward beyond the usual ones
    bool wholeSession = false;  // its session id is needed whole, for a link; other ids are always cut
    // Other programs read this tool's settings file and run its hooks as their own. A name that only they put at the
    // top of the hook's input marks such a run: the hook says nothing.
    std::span<const std::string_view> foreignFields = {};
};

}  // namespace tl
