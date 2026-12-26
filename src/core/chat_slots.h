// In-memory shortcuts for the current chats. Only the engine updates them.
#pragma once
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "core/config.h"
#include "core/status.h"

namespace tl {

struct ChatLights {
    Status a = Status::Idle, b = Status::Idle, others = Status::Idle;
};

bool usesSlot(const Keys &keys, ChatSlot slot);

class ChatSlots {
public:
    void configure(const Keys &keys);
    // Keep surviving assignments, then fill empty keys in board order. The same snapshot drives the
    // shortcuts, the tray and, for the Multi-agent layout, the lights.
    std::optional<ChatLights> assign(std::vector<SessionInfo> &sessions);
    void pin(ChatSlot slot, const std::string &tool, const std::string &session, bool pinned);

private:
    struct Place {
        std::string tool, session;
        bool pinned = false;
        bool matches(const std::string &app, const std::string &id) const { return tool == app && session == id; }
    };
    Place a_, b_;
    bool useA_ = false, useB_ = false, multi_ = false;
};

}  // namespace tl
