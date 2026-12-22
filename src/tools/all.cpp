#include "tools/list.h"
#include "tools/tool.h"

namespace tl {

namespace claude { extern const Tool tool; }
namespace codex { extern const Tool tool; }

namespace {

constexpr const Tool *kTools[] = {&claude::tool, &codex::tool};
static_assert(std::size(kTools) == kHookTools.size(), "list.h and all.cpp name the same tools");

}  // namespace

std::span<const Tool *const> allTools() { return kTools; }

const Tool *findTool(std::string_view id) {
    for (const Tool *tool : kTools)
        if (tool->hook->id == id) return tool;
    return nullptr;
}

std::optional<Event> readEvent(std::string_view datagram) {
    auto event = parseEvent(datagram);
    if (event)
        if (const Tool *tool = findTool(event->tool)) tool->translate(*event);
    return event;
}

}  // namespace tl
