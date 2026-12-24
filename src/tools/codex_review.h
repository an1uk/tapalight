// Who answers Codex's requests for permission: the user, or a reviewer of its own.
#pragma once
#include <string_view>

namespace tl::codex {

// Whether this config.toml plainly says that Codex's own reviewer does. What it does not say plainly counts as no.
// Only the lines before the first table are looked at. A single chat may still have been set otherwise.
bool reviewsItself(std::string_view configToml);

}  // namespace tl::codex
