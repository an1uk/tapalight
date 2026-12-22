// The words the window and the tray show. No windows here, so that the tests can reach them.
#pragma once
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "app/hid_port.h"
#include "core/settings.h"
#include "core/status.h"

namespace tl {

// A problem string (UTF-8) as Windows shows it. Never throws for what the string holds.
std::wstring shown_text(std::string_view text);
std::wstring status_text(Status status, bool paused);
std::wstring tool_row_text(Link link, std::string_view problem, std::optional<double> secondsSinceHeard);
// Nothing for keypad means it has not been asked yet.
std::wstring keypad_line_text(std::optional<Keypad> keypad, bool restoreOwed);
// Cut to what a tray tooltip holds.
std::wstring tray_tooltip_text(Status status, bool paused, const std::optional<std::string> &problem);
// Everything that is wrong now, for the window: what was just tried, the engine's problem, then each
// tool's after its name. A message is listed once.
std::wstring window_problem_text(const std::string &action, const std::optional<std::string> &engine,
                                 const std::vector<std::pair<std::wstring, std::string>> &tools);
// A problem as one line of a menu: shortened in the middle, and with no & taken for a mnemonic.
std::wstring menu_text(std::string_view problem);

}  // namespace tl
