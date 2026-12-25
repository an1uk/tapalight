// The list of AI chats on the screen, while a key has it open. It never takes the keyboard from the app in front: the
// keypad alone works it. Used by the window thread alone.
#pragma once
#include <windows.h>

#include <optional>
#include <string>
#include <vector>

#include "actions/picker.h"
#include "app/labels.h"
#include "core/looks.h"

namespace tl {

class PickerWindow {
public:
    // Any program can read a window's text, so it holds no chat, unless they are pretended: simulated, for the tests.
    PickerWindow(HINSTANCE instance, bool simulated);
    ~PickerWindow() { close(); }
    PickerWindow(const PickerWindow &) = delete;
    PickerWindow &operator=(const PickerWindow &) = delete;

    // Draws the list as it is now, in the middle of the screen that is in use; nothing closes it.
    void show(const std::optional<PickerView> &view, const Looks &looks);

private:
    struct Row {
        PickerRow words;
        std::optional<COLORREF> dot;
        bool operator==(const Row &) const = default;
    };

    static LRESULT CALLBACK proc(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
    bool open();
    void close();
    void layOut();
    void paint(HDC dc) const;
    int scaled(int size) const { return MulDiv(size, static_cast<int>(dpi_), 96); }

    HINSTANCE instance_;
    bool simulated_;
    HWND window_ = nullptr;
    HFONT font_ = nullptr;
    UINT dpi_ = 96;
    int rowHeight_ = 0;
    std::vector<Row> rows_;
    size_t chosen_ = 0;
};

}  // namespace tl
