#pragma once
#include <windows.h>

#include <optional>
#include <string>

#include "core/config.h"

namespace tl {

// With a config, ask for a saved layout name. Otherwise an empty string clears the nickname.
std::optional<std::wstring> askName(HINSTANCE instance, HWND owner, const std::wstring &initial,
                                    const Config *layouts = nullptr);

}  // namespace tl
