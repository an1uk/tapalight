// What Codex has recorded about hooks it was asked to trust. Read only: the answer is the user's to give.
// Built on Linux too, for the fuzzer: it must reach no Windows header.
#pragma once
#include <span>
#include <string_view>

#include "core/settings.h"

namespace tl::codex {

// Whether that config.toml, as Codex writes it, holds a trusted hash for each of those hooks of that hooks file,
// and turns none of them off. False for no hooks at all. The hash itself cannot be checked here: Codex computes
// it from its own form of the hook.
bool trusts(std::string_view configToml, std::wstring_view hooksFile, std::span<const HookPlace> hooks);

}  // namespace tl::codex
