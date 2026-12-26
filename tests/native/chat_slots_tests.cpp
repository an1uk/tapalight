// The two chat keys keep their identity even as the board changes its order.
#include <algorithm>

#include "check.h"
#include "core/chat_slots.h"

using namespace tl;

namespace {
std::vector<SessionInfo> chats() {
    return {{"codex", "same", Status::Attention, 8}, {"claude", "same", Status::Running, 7},
            {"codex", "third", Status::Running, 6}, {"codex", "fourth", Status::Running, 5}};
}
}  // namespace

TEST(The_keys_follow_tool_and_session_and_the_dial_follows_the_most_urgent_other_chat) {
    ChatSlots slots;
    slots.configure(findLayout("multi")->keys);
    auto all = chats();
    const auto first = slots.assign(all);
    REQUIRE(first);
    CHECK(first->a == Status::Attention && first->b == Status::Running && first->others == Status::Running);
    all[0].status = Status::Done;
    all[1].status = Status::Failed;
    all[2].status = Status::Attention;
    all[3].status = Status::Done;
    std::reverse(all.begin(), all.end());
    const auto next = slots.assign(all);
    REQUIRE(next);
    CHECK(next->a == Status::Done && next->b == Status::Failed && next->others == Status::Attention);
    all.pop_back();
    const auto fewer = slots.assign(all);
    REQUIRE(fewer);
    CHECK(all[0].slot == ChatSlot::A && all[2].slot == ChatSlot::B);
    CHECK(fewer->b == Status::Failed && fewer->others == Status::Attention);
}

TEST(Pinning_swaps_occupied_keys_and_only_releases_the_matching_pin) {
    ChatSlots slots;
    slots.configure(findLayout("multi")->keys);
    auto all = chats();
    slots.assign(all);
    slots.pin(ChatSlot::A, "codex", "third", true);
    slots.assign(all);
    CHECK(all[2].slot == ChatSlot::A && all[2].pinned && all[0].slot == ChatSlot::Unassigned);
    slots.pin(ChatSlot::B, "codex", "third", true);
    slots.assign(all);
    CHECK(all[2].slot == ChatSlot::B && all[2].pinned);
    CHECK(all[1].slot == ChatSlot::A && !all[1].pinned);
    slots.pin(ChatSlot::B, "claude", "same", false);
    slots.assign(all);
    CHECK(all[2].pinned);
    slots.pin(ChatSlot::B, "codex", "third", false);
    slots.assign(all);
    CHECK(all[0].slot == ChatSlot::B && !all[0].pinned && all[2].slot == ChatSlot::Unassigned);
    slots.pin(ChatSlot::A, "codex", "fourth", true);
    slots.assign(all);
    all.pop_back();
    slots.assign(all);
    CHECK(all[1].slot == ChatSlot::A && !all[1].pinned && all[0].slot == ChatSlot::B);
}

TEST(A_custom_shortcut_alone_does_not_split_the_lights_or_reserve_an_unused_key) {
    ChatSlots slots;
    Keys keys;
    keys.press.action = "ai-slot-b";
    slots.configure(keys);
    auto all = chats();
    CHECK(!slots.assign(all));
    CHECK(all[0].slot == ChatSlot::B && all[1].slot == ChatSlot::Unassigned);
    slots.pin(ChatSlot::B, "codex", "third", true);
    slots.configure({});
    slots.configure(keys);
    CHECK(!slots.assign(all));
    CHECK(all[0].slot == ChatSlot::B && !all[0].pinned && !all[2].pinned);
}
