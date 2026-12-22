// Other tools than the real ones, for the length of a test.
#pragma once
#include <vector>

#include "tools/tool.h"

namespace {

using namespace tl;

struct OtherTools {
    inline static std::vector<const Tool *> list;
    std::span<const Tool *const> (*before)() = allTools;
    explicit OtherTools(std::vector<const Tool *> tools) {
        list = std::move(tools);
        allTools = []() -> std::span<const Tool *const> { return list; };
    }
    ~OtherTools() { allTools = before; }
};

// A tool with no more than its hooks need, and what else it is given.
inline Tool toolWith(const HookTool &hook, const AiApp *app = nullptr, const char *terminalDictation = nullptr) {
    return {.hook = &hook, .name = L"Other", .storageKey = hook.id, .variable = L"", .folder = L"", .file = L"",
            .events = {}, .entry = nullptr, .translate = [](Event &) {}, .cannotReport = L"", .connectedNote = L"",
            .app = app, .terminalDictation = terminalDictation};
}

}  // namespace
