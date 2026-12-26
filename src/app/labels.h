// The words the window and the tray show. No windows here, so that the tests can reach them.
#pragma once
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "actions/action.h"
#include "app/hid_port.h"
#include "core/settings.h"
#include "core/status.h"

namespace tl {

// A problem string (UTF-8) as Windows shows it. Never throws for what the string holds.
std::wstring shown_text(std::string_view text);
std::wstring status_text(Status status, bool paused);
// The order to list things in that have these names: those that are connected first, then by name.
std::vector<size_t> listed_order(const std::vector<std::pair<bool, std::wstring>> &connectedAndName);
// waitingIn: the tool's name, if its user has still to accept the hooks there. One that is heard from has.
std::wstring tool_row_text(Link link, std::string_view problem, std::optional<double> secondsSinceHeard,
                           const wchar_t *waitingIn = nullptr);
// Nothing for keypad means it has not been asked yet.
std::wstring keypad_line_text(std::optional<Keypad> keypad, bool restoreOwed);
// Cut to what a tray tooltip holds.
std::wstring tray_tooltip_text(Status status, bool paused, const std::optional<std::string> &problem);
std::wstring voice_text(Voice voice);
std::vector<std::pair<Status, std::wstring>> tray_counts(const std::vector<SessionInfo> &sessions);
// Everything that is wrong now, for the window: what was just tried, what is wrong with the lights and keys, then
// each tool's problem after its name. A message is listed once.
std::wstring window_problem_text(const std::string &action, const std::vector<std::string> &problems,
                                 const std::vector<std::pair<std::wstring, std::string>> &tools);
// A problem as one line of a menu: shortened in the middle, and with no & taken for a mnemonic.
std::wstring menu_text(std::string_view problem);

// A tool's app as it is listed, with the tool's own name after it if another tool has an app of that name.
std::wstring app_name(const Tool &tool);
// An action as it is listed: its group first, as a drop-down list has no headings.
std::wstring action_text(const Action &action);
// The same for one that was chosen, with the app it is for if it is for one.
std::wstring chosen_text(const Action &action, const Binding &binding);
// What a keycap in the picture of the keypad shows for it: a word or two.
std::wstring cap_text(const Action &action, const Binding &binding);
// What a screen reader calls that keycap: the control, then all of what it does.
std::wstring cap_name(std::wstring_view control, const Action &action, const Binding &binding);
// A chat in the list to choose from: whose it is, where it works, and how it is or for how long it has waited.
struct PickerRow {
    std::wstring tool, folder, state;
    std::wstring destination = {};
    bool operator==(const PickerRow &) const = default;
};
PickerRow picker_row(const SessionInfo &session, double now, std::string_view failedLink = {});
PickerRow option_row(const PickerOption &option, double now);
std::wstring tray_chat(const PickerRow &row, bool showDestination);
std::wstring tray_request(const PickerRow &row, const Request &request, double now);
// Remembers letters between openings of the list, independently of its order. Only the last list is kept.
class PickerLabels {
public:
    std::vector<PickerRow> rows(const PickerView &view);

private:
    std::map<std::pair<std::string, std::string>, size_t> letters_;  // tool and session id
};
// Of these chats that wait, for a message that Windows keeps: which tool it is, or how many there are. No folder.
std::wstring alert_text(const std::vector<SessionInfo> &waiting);
// The text of the list's window. Any program can read it, so it holds no chat unless they are pretended.
std::wstring picker_title(const std::vector<PickerRow> &rows, size_t chosen, bool simulated);
// The accessible name while the list is open. Only the highlighted row and its position.
std::wstring picker_selection(const std::vector<PickerRow> &rows, size_t chosen);
// The row at the top, where the list shows that many at once.
size_t picker_first(size_t chosen, size_t shown);
// Which control was pressed, 0 to 5 in the keypad's own order.
std::wstring pressed_text(int key);
// Why a typed or recorded shortcut cannot be used; empty if it can.
std::wstring shortcut_problem(std::string_view text, bool forDictation);
// The same for an app that hears no key a program sends: why the keypad cannot send it by itself, in that layout.
std::wstring real_key_problem(std::string_view text, const ScanCodes &layout);
// What to know about one that can.
std::wstring shortcut_warning(std::string_view text);
// What was typed to be opened, without the quotes that Windows puts around a copied path.
std::string typed_target(std::wstring_view text);
// Why it cannot be opened; empty if it can. It need not be there now.
std::wstring target_problem(std::string_view target);

}  // namespace tl
