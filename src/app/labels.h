// The words the window and the tray show. No windows here, so that the tests can reach them.
#pragma once
#include <optional>
#include <string>
#include <string_view>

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

}  // namespace tl
