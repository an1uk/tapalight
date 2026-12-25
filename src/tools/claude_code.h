// Claude Code, as the hook program sees it.
#pragma once
#include "tools/hook_tool.h"

namespace tl::claude {

// Cursor reads Claude Code's settings file and runs its hooks as its own. It puts cursor_version in what it gives
// every hook: from its documentation, which now calls it Grok Build, read on 2026-12-24.
inline constexpr std::string_view kForeignFields[] = {"cursor_version"};

// The variable is in no documentation. A hook run by Claude's app was seen to have it on 2026-12-25.
inline constexpr HookTool hook{
    "claude", {}, {}, false, kForeignFields, L"CLAUDE_CODE_HOST_SESSION_ID", "local_"};

}  // namespace tl::claude
