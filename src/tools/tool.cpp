// Finds things in the list of tools, whichever they are.
#include "tools/tool.h"

#include <algorithm>

namespace tl {

const Tool *findTool(std::string_view id) {
    for (const Tool *tool : allTools())
        if (tool->hook->id == id) return tool;
    return nullptr;
}

bool runsAs(const Tool &tool, std::wstring_view program) {
    return tool.app && std::ranges::find(tool.app->programs, program) != tool.app->programs.end();
}

const Tool *findProgram(std::wstring_view program) {
    for (const Tool *tool : allTools())
        if (runsAs(*tool, program)) return tool;
    return nullptr;
}

const char *ownDictation(const Tool &tool, bool inTerminal) {
    return inTerminal ? tool.terminalDictation : tool.app ? tool.app->dictation : nullptr;
}

const Tool *dictationOwner(const Tool &tool) {
    if (!tool.app) return nullptr;
    for (const Tool *other : allTools())
        if (ownDictation(*other, false) &&
            std::ranges::any_of(tool.app->programs, [&](const auto program) { return runsAs(*other, program); }))
            return other == &tool ? other : dictationOwner(*other);  // which may share another with one before it
    return nullptr;
}

std::string linkScheme(std::string_view uri) {
    const auto scheme = uri.substr(0, uri.find(':') + 1);  // with the colon; empty if there is none
    if (scheme.size() < 2) return {};
    for (const Tool *tool : allTools())
        if (const AiApp *app = tool->app)
            for (const char *link : {app->waitingLink, app->newLink, app->sessionLink, app->hostLink})
                if (link && std::string_view(link).starts_with(scheme))
                    return std::string(scheme.substr(0, scheme.size() - 1));
    return {};
}

std::optional<Event> readEvent(std::string_view datagram) {
    auto event = parseEvent(datagram);
    if (event)
        if (const Tool *tool = findTool(event->tool)) tool->translate(*event);
    return event;
}

}  // namespace tl
