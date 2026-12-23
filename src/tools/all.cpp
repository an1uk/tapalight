#include "tools/list.h"
#include "tools/tool.h"

namespace tl {

namespace claude { extern const Tool tool; }
namespace codex { extern const Tool tool; }

namespace {

constexpr const Tool *kTools[] = {&claude::tool, &codex::tool};
static_assert(std::size(kTools) == kHookTools.size(), "list.h and all.cpp name the same tools");

}  // namespace

std::span<const Tool *const> (*allTools)() = []() -> std::span<const Tool *const> { return kTools; };

}  // namespace tl
