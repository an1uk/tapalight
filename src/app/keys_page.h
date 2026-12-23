// The page "Keys and dial" of the settings window: what each control does. Its controls are the window's own.
#pragma once
#include <windows.h>

#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "actions/action.h"

namespace tl {

class Model;

class KeysPage {
public:
    // Messages to the window that are for message().
    static constexpr UINT kSeen = WM_APP + 20, kListClosed = WM_APP + 21;

    // changed() is called after the user has chosen something.
    KeysPage(HINSTANCE instance, Model &model, std::function<void()> changed);

    void build(HWND dialog);
    // Puts what is configured into the controls.
    void fill();
    // While watching, a control that is used is shown here and its action is not done.
    void watch(bool watching);
    // True if it was this page's.
    bool command(int id, int code);
    bool message(UINT message, WPARAM wParam);
    // The brush for a control that is to stand out, or nullptr.
    HBRUSH colour(HWND control, HDC dc) const;
    // The window is about to close: a choice made a moment ago is taken.
    void closing();
    // The window is gone.
    void closed();
    // What screen readers are to call the buttons that say only "...".
    static std::vector<std::pair<int, std::wstring>> buttonNames();

private:
    const Action &selected(int row) const;
    void choose(int row);
    void ask(int row, const Action &action);
    void store();
    void seen(int key);
    void light(int row, const std::wstring &hint);

    HINSTANCE instance_;
    Model &model_;
    std::function<void()> changed_;
    HWND dialog_ = nullptr;
    bool watching_ = false;
    int lit_ = -1;        // the row of the control just used
    int open_ = -1;       // the row whose list is open
    unsigned ended_ = 0;  // rows, as bits, whose list was closed by choosing something in it
    int waiting_ = -1;    // the row changed without opening its list
};

}  // namespace tl
