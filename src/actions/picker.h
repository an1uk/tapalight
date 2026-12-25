// The list of AI chats that a key opens and the dial chooses from. Only what it holds: no window, no clock, no I/O.
#pragma once
#include <cstddef>
#include <optional>
#include <vector>

#include "core/status.h"

namespace tl {

// The list as it is to be drawn.
struct PickerView {
    std::vector<SessionInfo> rows;
    size_t chosen = 0;
    double now = 0;  // for how long each has waited
};

class Picker {
public:
    // The newest wait is first, and chosen. False, and there is no list, without any session.
    bool open(std::vector<SessionInfo> sessions, double now);
    bool isOpen() const { return !rows_.empty(); }
    void turn(bool right, double now);  // stops at the ends
    // Brings each row up to date where it stands, so that no chat slides under the choice. New ones go last, and those
    // that are gone are taken out. It closes if the chosen one is.
    void refresh(const std::vector<SessionInfo> &sessions);
    bool expired(double now) const;      // it was not touched for a while
    std::optional<SessionInfo> close();  // the chosen one; nothing if it was not open
    PickerView view(double now) const { return {rows_, chosen_, now}; }

private:
    std::vector<SessionInfo> rows_;
    size_t chosen_ = 0;
    double touched_ = 0;
};

}  // namespace tl
