// The page "Keys and dial" of the settings window: a picture of the keypad, and under it what the control chosen in
// the picture can do. Its controls are the window's own, but for the keycaps, which are the picture's.
#pragma once
#include <windows.h>

#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "actions/action.h"
#include "app/keypad_picture.h"

namespace tl {

class Model;

class KeysPage {
public:
    // Messages to the window that are for message().
    static constexpr UINT kSeen = WM_APP + 20, kListClosed = WM_APP + 21;

    // changed() is called after the user has chosen something.
    KeysPage(HINSTANCE instance, Model &model, std::function<void()> changed);

    // The kinds of window the page has in IDD_SETTINGS.
    static void registerClasses(HINSTANCE instance);
    void build(HWND dialog);
    // Puts what is configured into the controls.
    void fill();
    void layoutChanged();  // selected from the tray or keypad
    // While watching, a control that is used is shown here and its action is not done.
    void watch(bool watching);
    // Whether that control of the page is to be seen while the page is: some are there only at times.
    bool shows(int id) const;
    // True if it was this page's.
    bool command(int id, int code);
    bool message(UINT message, WPARAM wParam);
    // The window is about to close: a choice made a moment ago is taken.
    void closing();
    // The window is gone.
    void closed();
    // What screen readers are to call the controls that nothing before them names.
    static std::vector<std::pair<int, std::wstring>> buttonNames();

private:
    const Action &action(int control) const;
    bool inFront() const;
    void select(int control);
    void clicked(int place);
    void choose(const Action &action);
    void chooseFrom(int list);
    void ask(int control, const Action &action);
    void use(const std::wstring &name);
    void saveAs();
    void store();
    // Takes a choice that is waiting for more to come. One that has to ask something is dropped if it may not.
    void takeWaiting(bool mayAsk);
    void showKeypad();
    void seen(int key);
    void light(int control, const std::wstring &hint);

    HINSTANCE instance_;
    Model &model_;
    std::function<void()> changed_;
    HWND dialog_ = nullptr;
    KeypadPicture picture_;
    bool watching_ = false;
    bool offering_ = false;  // a layout is offered, and the choices are not shown
    bool asking_ = false;    // a dialog of the page is open
    bool other_ = false;     // "Something else" was asked for, and nothing chosen for it yet
    int selected_ = 0;       // the control that is being set
    int lit_ = -1;           // the control just used on the keypad
    int open_ = -1;          // the list that is open
    unsigned ended_ = 0;     // lists, as bits, that were closed by choosing something in them
    int waiting_ = -1;       // the list that was changed without being opened, or the choices
    const Action *pending_ = nullptr;        // the choice that waits, if it was among the choices
    std::vector<const Action *> places_;     // what each choice shown is; nullptr is "Something else"
    std::vector<std::wstring> layoutRows_;
    int otherKind_ = -1;                     // the kind of control whose actions the list of the rest holds
};

}  // namespace tl
