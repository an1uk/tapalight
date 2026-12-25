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

bool Picker::open(std::vector<SessionInfo> sessions, double now) {
    rows_ = std::move(sessions);
    std::ranges::stable_sort(rows_, {}, placeOf);
    chosen_ = 0;
    touched_ = now;
    return isOpen();
}

void Picker::turn(bool right, double now) {
    if (!isOpen()) return;
    touched_ = now;
    if (right) chosen_ = std::min(chosen_ + 1, rows_.size() - 1);
    else if (chosen_) --chosen_;
}

void Picker::refresh(const std::vector<SessionInfo> &sessions) {
    if (!isOpen()) return;
    std::vector<SessionInfo> rows;
    std::optional<size_t> chosen;
    for (size_t i = 0; i < rows_.size(); i++) {
        const auto still = std::ranges::find_if(sessions, [&](const SessionInfo &s) { return same(s, rows_[i]); });
        if (still == sessions.end()) continue;
        if (i == chosen_) chosen = rows.size();
        rows.push_back(*still);
    }
    for (const SessionInfo &session : sessions)
        if (std::ranges::none_of(rows, [&](const SessionInfo &row) { return same(row, session); }))
            rows.push_back(session);
    if (!chosen) rows.clear();
    rows_ = std::move(rows);
    chosen_ = chosen.value_or(0);
}

bool Picker::expired(double now) const { return isOpen() && now - touched_ >= kUntouched; }

std::optional<SessionInfo> Picker::close() {
    if (!isOpen()) return std::nullopt;
    SessionInfo session = std::move(rows_[chosen_]);
    rows_.clear();
    chosen_ = 0;
    return session;
}

}  // namespace tl
