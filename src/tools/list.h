// Every tool, for the hook program. To add one: its two files, a line here and a line in all.cpp.
#pragma once
#include <array>

#include "tools/claude_code.h"
#include "tools/codex.h"

namespace tl {

inline constexpr std::array kHookTools{claude::hook, codex::hook};

}  // namespace tl
