// The About box: what this is, which version, and the links to its source and to support it.
#pragma once
#include <windows.h>

#include <functional>
#include <string>

namespace tl {

// Returns when it is closed. open is given the link the user chose, and is false if it could not open it.
void showAbout(HINSTANCE instance, HWND owner, const std::function<bool(const std::string &)> &open);

}  // namespace tl
