#include "actions/picker.h"

#include <algorithm>
#include <utility>

namespace tl {
namespace {

constexpr double kUntouched = 4;  // seconds

// A place in the list, the first being the least. One that is done comes before one that failed, unlike in the lights.
// A wait goes by its newest request: an approved command counts as a wait until it ends, and would else stay on top.
auto placeOf(const SessionInfo &session) {
    const int group = session.status == Status::Attention ? 0
                      : session.status == Status::Done    ? 1
                      : session.status == Status::Failed  ? 2
                                                          : 3;
    return std::pair(group, group ? -session.since : -session.asked);
}

bool same(const SessionInfo &a, const SessionInfo &b) { return a.tool == b.tool && a.session == b.session; }

}  // namespace

bool Picker::open(std::vector<SessionInfo> sessions, double now, std::string failedLink, bool waitingOnly) {
    back(now);
    waitingOnly_ = waitingOnly && std::ranges::find(sessions, Status::Attention, &SessionInfo::status) != sessions.end();
    if (waitingOnly_) std::erase_if(sessions, [](const SessionInfo &s) { return s.status != Status::Attention; });
    rows_ = std::move(sessions);
    failedLink_ = std::move(failedLink);
    std::ranges::stable_sort(rows_, {}, placeOf);
    chosen_ = 0;
    return isOpen();
}

void Picker::openLayouts(const std::vector<std::wstring> &names, double now) {
    open({}, now);
    for (const auto &name : names) options_.push_back({.command = PickerCommand::Layout, .layout = name});
}

void Picker::manage(bool slotA, bool slotB, double now) {
    if (rows_.empty() || hasOptions()) return;
    touched_ = now;
    const auto &chat = selected();
    options_.push_back({PickerCommand::Open});
    const auto pin = [&](ChatSlot slot) {
        const bool pinned = chat.slot == slot && chat.pinned;
        options_.push_back({pinned ? PickerCommand::Unpin : PickerCommand::Pin, slot});
    };
    if (slotA) pin(ChatSlot::A);
    if (slotB) pin(ChatSlot::B);
    if (chat.completion) options_.push_back({.command = PickerCommand::Clear, .completion = chat.completion});
    const auto offer = [&](const Request &request, Reminder choice) {
        options_.push_back({.command = PickerCommand::Remind, .reminder = choice, .request = request});
    };
    for (const auto &r : chat.requests) {
        offer(r, Reminder::Seen);
        offer(r, Reminder::FiveMinutes);
        offer(r, Reminder::FifteenMinutes);
    }
    for (const auto &r : chat.muted) offer(r, Reminder::Restore);
    options_.push_back({PickerCommand::Back});
}

void Picker::back(double now) {
    options_.clear();
    option_ = 0;
    touched_ = now;
}

void Picker::turn(bool right, double now) {
    if (!isOpen()) return;
    touched_ = now;
    auto &position = hasOptions() ? option_ : chosen_;
    const size_t count = hasOptions() ? options_.size() : rows_.size();
    if (right) position = std::min(position + 1, count - 1);
    else if (position) --position;
}

void Picker::refresh(const std::vector<SessionInfo> &sessions) {
    if (rows_.empty()) return;  // a layout list has no chats
    std::vector<SessionInfo> rows;
    std::optional<size_t> chosen;
    for (size_t i = 0; i < rows_.size(); i++) {
        const auto still = std::ranges::find_if(sessions, [&](const SessionInfo &s) { return same(s, rows_[i]); });
        if (still == sessions.end() || (waitingOnly_ && still->status != Status::Attention)) continue;
        if (i == chosen_) chosen = rows.size();
        rows.push_back(*still);
    }
    for (const SessionInfo &session : sessions)
        if ((!waitingOnly_ || session.status == Status::Attention) &&
            std::ranges::none_of(rows, [&](const SessionInfo &row) { return same(row, session); }))
            rows.push_back(session);
    if (!chosen) {
        rows.clear();
        failedLink_.clear();
        options_.clear();
        option_ = 0;
    }
    rows_ = std::move(rows);
    chosen_ = chosen.value_or(0);
}

bool Picker::expired(double now) const { return isOpen() && now - touched_ >= (hasOptions() ? 8 : kUntouched); }

std::optional<SessionInfo> Picker::close() {
    options_.clear();
    option_ = 0;
    if (rows_.empty()) return std::nullopt;
    SessionInfo session = std::move(rows_[chosen_]);
    rows_.clear();
    failedLink_.clear();
    chosen_ = 0;
    return session;
}

}  // namespace tl
