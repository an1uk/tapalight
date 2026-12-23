// The text of a control, for the window and its dialogs.
#pragma once
#include <windows.h>

#include <string>

namespace tl {

inline std::wstring textOf(HWND control) {
    std::wstring text(static_cast<size_t>(GetWindowTextLengthW(control)) + 1, L'\0');
    text.resize(static_cast<size_t>(GetWindowTextW(control, text.data(), static_cast<int>(text.size()))));
    return text;
}

// True if it said something else before. Setting the same again would flicker.
inline bool setText(HWND control, const std::wstring &text) {
    return textOf(control) != text && SetWindowTextW(control, text.c_str());
}

}  // namespace tl
