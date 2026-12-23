// Dark windows while Windows is set to dark for apps. This knows the colours and what Windows has to be told; a window
// calls followTheme() when it opens and hands on its messages. While Windows is light, or in high contrast, all is
// drawn as Windows does it. Used by the window thread alone.
#pragma once
#include <windows.h>

#include <functional>
#include <optional>

namespace tl {

// What is drawn in dark windows. The tests see to it that it can be read.
struct Palette {
    COLORREF back, field, button, hot, pressed;  // backgrounds: the window's, a box's or list's, a button's
    COLORREF text, disabled, link;
    COLORREF muted;               // words about what is not in force yet
    COLORREF edge, disabledEdge, focus;
    COLORREF accent;              // the line under the tab that is in front
    COLORREF marked, markedText;  // what is to stand out for a moment
};
constexpr Palette kDark = {.back = RGB(0x20, 0x20, 0x20),
                           .field = RGB(0x2B, 0x2B, 0x2B),
                           .button = RGB(0x33, 0x33, 0x33),
                           .hot = RGB(0x3D, 0x3D, 0x3D),
                           .pressed = RGB(0x28, 0x28, 0x28),
                           .text = RGB(0xF0, 0xF0, 0xF0),
                           .disabled = RGB(0x8C, 0x8C, 0x8C),
                           .link = RGB(0x6C, 0xB8, 0xF5),
                           .muted = RGB(0xB4, 0xB4, 0xB4),
                           .edge = RGB(0x9B, 0x9B, 0x9B),
                           .disabledEdge = RGB(0x70, 0x70, 0x70),
                           .focus = RGB(0xFF, 0xFF, 0xFF),
                           .accent = RGB(0x4C, 0xA6, 0xE8),
                           .marked = RGB(0x00, 0x5F, 0xB8),
                           .markedText = RGB(0xFF, 0xFF, 0xFF)};

// What Windows is set to, and whether it has all that dark windows need.
struct ThemeSetting {
    bool dark = false, highContrast = false, able = true;
};
constexpr bool drawnDark(const ThemeSetting &setting) {
    return setting.dark && !setting.highContrast && setting.able;
}

// For --simulate: asks this instead of Windows from now on.
void readThemeFrom(std::function<ThemeSetting()> source);

// Looks at the setting again. For the tray menu, which is no window of ours.
void refreshTheme();
// Gives a window that is being opened, with all that is in it now, the theme, and keeps it up to date until it closes.
void followTheme(HWND window);
// What to return for a message about colour or drawing, or nothing if it is to be handled as ever. It is also how the
// theme hears of changes.
std::optional<LRESULT> themeMessage(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
// The same for a dialog, as its procedure is to return it.
INT_PTR themeDialogMessage(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam);

// These set the colours of the text and return the brush for what is behind it: in what is to stand out, and in the
// upper part of a message.
HBRUSH markedColours(HDC dc);
HBRUSH messageColours(HDC dc);
// What the picture of the keypad is drawn in: the dark colours while the windows are dark, else the system's, which
// in high contrast are the user's own. Nothing but the system's is used then, as for all else in the windows.
struct PictureColours {
    COLORREF around, body, bodyEdge;      // the window behind the keypad, and the keypad under its caps
    COLORREF cap, capEdge, text, muted;   // a keycap, and words on it that are in force or only offered
    COLORREF chosen;                      // the edge of the control that is being set
    COLORREF marked, markedText, focus;
};
PictureColours pictureColours();
// Draws an owner-drawn button that is a swatch of that colour.
void drawSwatch(const DRAWITEMSTRUCT &item, COLORREF colour);

}  // namespace tl
