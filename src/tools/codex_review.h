// Who answers Codex's requests for permission: the user, or a reviewer of its own.
// Built on Linux too, for the fuzzer: it must reach no Windows header.
#pragma once
#include <string_view>

namespace tl::codex {

// Whether this config.toml plainly says that Codex's own reviewer does. What it does not say plainly counts as no.
// Settings are read only from the lines before the first table; a table named approval_policy or profile, wherever
// it stands, still makes the answer no. A single chat may still have been set otherwise.
bool reviewsItself(std::string_view configToml);

}  // namespace tl::codex
