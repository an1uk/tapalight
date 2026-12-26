// The notification-area icon and its menu. It owns the settings window and keeps both up to date.
#pragma once
#include <windows.h>
#include <shellapi.h>

#include <functional>
#include <string>

#include "app/labels.h"
#include "app/picker_window.h"
#include "app/window.h"

namespace tl {

class Tray {
public:
    // What owner must hand to message(): the icon's own messages, and the engine's "something changed".
    static constexpr UINT kIcon = WM_APP + 10, kChanged = WM_APP + 11;

    // owner is a top-level window, so that it hears when Explorer has restarted. stop() restores the keypad,
    // and is false if it could not; quit() then ends the app. open() is the Model's.
    Tray(HINSTANCE instance, HWND owner, Engine &engine, Hands &hands, Connections &connections,
           PickerLabels &labels, PickerWindow &picker, const std::filesystem::path &data,
           std::function<bool(const std::string &)> open,
         std::function<bool()> stop, std::function<void()> quit);
    ~Tray() { close(); }

    // True if the message was one of the tray's. Never throws.
    bool message(UINT message, WPARAM wParam, LPARAM lParam);
    void refresh();
    // Shows a short message beside the clock for a moment. Windows leaves it out where the user wants quiet.
    // With later it may wait its turn behind another message; otherwise it is shown now or never.
    void say(const std::wstring &text, bool later = false, bool sound = false);
    HWND dialog() const { return window_.handle(); }
    const Looks &looks() const { return model_.config.looks; }
    // Takes away the window and the icon, for good.
    void close();

private:
    NOTIFYICONDATAW data() const;
    // Puts the icon there, or brings it up to date if it is; then the balloon, if it is still owed.
    void add();
    void modify();
    void menu(int x, int y);
    void switchLayout(const std::wstring &name);

    HWND owner_;
    UINT taskbarCreated_;
    Model model_;
    SettingsWindow window_;
    PickerLabels &labels_;  // shared with the keypad's list on this same thread
    PickerWindow &picker_;
    std::function<bool()> stop_;
    std::function<void()> quit_;
    HICON icon_ = nullptr;
    COLORREF colour_ = 0;
    std::wstring tip_;
    bool added_ = false, balloon_ = false, closed_ = false;
    bool toldNews_ = false;  // Snapshot::keysNews, once
};

}  // namespace tl
