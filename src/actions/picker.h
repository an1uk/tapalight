// The list of AI chats that a key opens and the dial chooses from. Only what it holds: no window, no clock, no I/O.
#pragma once
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "core/status.h"

namespace tl {

enum class PickerCommand { Open, Pin, Unpin, Clear, Remind, Back, Layout };

// The identities stay fixed while the user turns the dial, even if another request arrives.
struct PickerOption {
    PickerCommand command;
    ChatSlot slot = ChatSlot::Unassigned;
    Reminder reminder = Reminder::Seen;
    Request request = {};
    std::wstring layout = {};
    std::uint64_t completion = 0;
};

// The list as it is to be drawn.
struct PickerView {
    std::vector<SessionInfo> rows;
    size_t chosen = 0;
    double now = 0;  // for how long each has waited
    std::string failedLink = {};  // a direct link just tried by Review chats
    std::vector<PickerOption> options = {};
    size_t option = 0;
    bool canManage = false;
    std::vector<SessionInfo> hidden = {};  // still live, so their folder letters stay reserved
};

class Picker {
public:
    // The newest wait is first, and chosen. False, and there is no list, without any session.
    // waitingOnly falls back to the full list if no chat is waiting at the time of opening.
    bool open(std::vector<SessionInfo> sessions, double now, std::string failedLink = {}, bool waitingOnly = false);
    void openLayouts(const std::vector<std::wstring> &names, double now);
    void manage(bool slotA, bool slotB, double now);
    void back(double now);
    bool isOpen() const { return !rows_.empty() || !options_.empty(); }
    bool hasOptions() const { return !options_.empty(); }
    const PickerOption &option() const { return options_.at(option_); }
    const SessionInfo &selected() const { return rows_.at(chosen_); }
    bool linkChanged() const;
    bool waitingOnly() const { return waitingOnly_; }
    void turn(bool right, double now);  // stops at the ends
    // Brings each row up to date where it stands, so that no chat slides under the choice. New ones go last, and those
    // that are gone are taken out. It closes if the chosen one is.
    void refresh(std::vector<SessionInfo> sessions);
    bool expired(double now) const;      // it was not touched for a while
    std::optional<SessionInfo> close();  // the chosen one; nothing if it was not open
    PickerView view(double now) const { return {rows_, chosen_, now, failedLink_, options_, option_, false, hidden_}; }

private:
    void filter(std::vector<SessionInfo> &sessions);
    std::vector<SessionInfo> rows_, hidden_;
    std::string failedLink_;
    bool waitingOnly_ = false;
    size_t chosen_ = 0;
    std::string linkAtSelection_;  // a refresh can change the destination without changing the session id
    double touched_ = 0;
    std::vector<PickerOption> options_;
    size_t option_ = 0;
};

}  // namespace tl
