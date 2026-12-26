#include "core/chat_slots.h"

#include <algorithm>

namespace tl {

bool usesSlot(const Keys &keys, ChatSlot slot) {
    const std::string_view id = slot == ChatSlot::A ? "ai-slot-a" : "ai-slot-b";
    for (const auto *key : {&keys.left, &keys.middle, &keys.right, &keys.press})
        if (key->action == id) return true;
    return false;
}

void ChatSlots::configure(const Keys &keys) {
    useA_ = usesSlot(keys, ChatSlot::A);
    useB_ = usesSlot(keys, ChatSlot::B);
    if (!useA_) a_ = {};
    if (!useB_) b_ = {};
    multi_ = layoutOf(keys) == findLayout("multi");
}

std::optional<ChatLights> ChatSlots::assign(std::vector<SessionInfo> &sessions) {
    for (auto &session : sessions) {
        session.slot = ChatSlot::Unassigned;
        session.pinned = false;
        session.hasKeyLight = false;
    }
    if (!useA_ && !useB_) return std::nullopt;
    // Reserve both places before filling either vacancy. B never slides to A when A disappears.
    const auto keep = [&](Place &place, ChatSlot slot) {
        const auto current = std::ranges::find_if(sessions, [&](const auto &s) {
            return place.matches(s.tool, s.session);
        });
        if (current == sessions.end()) {
            place = {};
            return;
        }
        current->slot = slot;
        current->pinned = place.pinned;
    };
    if (useA_) keep(a_, ChatSlot::A);
    if (useB_) keep(b_, ChatSlot::B);
    ChatLights lights;
    for (auto &s : sessions) {
        if (s.slot == ChatSlot::Unassigned) {
            if (useA_ && a_.session.empty()) {
                a_ = {s.tool, s.session};
                s.slot = ChatSlot::A;
            } else if (useB_ && b_.session.empty()) {
                b_ = {s.tool, s.session};
                s.slot = ChatSlot::B;
            }
        }
        s.hasKeyLight = multi_ && s.slot != ChatSlot::Unassigned;
        if (s.slot == ChatSlot::A) lights.a = s.status;
        else if (s.slot == ChatSlot::B) lights.b = s.status;
        else lights.others = std::max(lights.others, s.status);
    }
    return multi_ ? std::optional(lights) : std::nullopt;
}

void ChatSlots::pin(ChatSlot slot, const std::string &tool, const std::string &session, bool pinned) {
    if (slot == ChatSlot::Unassigned || !(slot == ChatSlot::A ? useA_ : useB_)) return;
    Place &target = slot == ChatSlot::A ? a_ : b_;
    Place &other = slot == ChatSlot::A ? b_ : a_;
    if (!pinned) {
        if (target.matches(tool, session) && target.pinned) target = {};
        return;
    }
    if (other.matches(tool, session)) std::swap(other, target);
    target = {tool, session, true};
}

}  // namespace tl
