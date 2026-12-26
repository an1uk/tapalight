// The keypad's lists and brief layout message. They leave the keyboard with the app in front.
// Used by the window thread alone.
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
    PickerWindow(HINSTANCE instance, bool simulated, PickerLabels &labels);
    ~PickerWindow() { close(); }
    PickerWindow(const PickerWindow &) = delete;
    PickerWindow &operator=(const PickerWindow &) = delete;

    // A missing or empty view closes the list. The layout message has its own timer.
    void show(const std::optional<PickerView> &view, const Looks &looks);
    void flashLayout(const std::wstring &name);
    void close();

private:
    struct Row {
        PickerRow words;
        std::optional<COLORREF> dot;
        bool operator==(const Row &) const = default;
    };

    static LRESULT CALLBACK proc(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
    bool open();
    void layOut();
    void paint(HDC dc) const;
    int scaled(int size) const { return MulDiv(size, static_cast<int>(dpi_), 96); }

    HINSTANCE instance_;
    bool simulated_;
    HWND window_ = nullptr;
    HFONT font_ = nullptr;
    UINT dpi_ = 96;
    int rowHeight_ = 0;
    PickerLabels &labels_;
    std::vector<Row> rows_;
    size_t chosen_ = 0;
    std::wstring heading_;
    bool hint_ = false, flashing_ = false;
};

}  // namespace tl
