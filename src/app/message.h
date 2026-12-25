// A message over a window of ours, as MessageBox shows it, which cannot be dark.
#pragma once
#include <windows.h>

#include <string>

namespace tl {

// Returns when it is closed, or its owner is. The app may have quit meanwhile. kind: MB_ICONINFORMATION or
// MB_ICONWARNING, for the icon and the sound. other: the words of a second button beside OK, if there is to be one.
// True only if it was closed with that button, and so never if the app has quit.
bool showMessage(HINSTANCE instance, HWND owner, const std::wstring &text, UINT kind, const std::wstring &other = {});

}  // namespace tl
