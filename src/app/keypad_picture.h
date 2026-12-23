// The picture of the keypad on the page "Keys and dial": three keycaps and the dial, each a real button that says
// what it does now. A child window; a click on a cap, or the focus coming to it, reaches the window that holds the
// picture as WM_COMMAND.
#pragma once
#include <windows.h>

#include <array>
#include <string>

#include "app/keypad_shape.h"

namespace tl {

class KeypadPicture {
public:
    // The left, the middle and the right key, the dial pressed, the dial turned: in that order everywhere here.
    static constexpr int kControls = 5;

    struct Shown {
        std::array<std::wstring, kControls> words;  // on the cap: a word or two
        std::array<std::wstring, kControls> names;  // for screen readers: the control and all of what it does
        int chosen = -1;       // the control that is being set, or -1
        int lit = -1;          // the one just used on the keypad, or -1
        bool preview = false;  // none of it is in force: an offer, and the caps cannot be chosen
        bool operator==(const Shown &) const = default;
    };

    // The kind of window IDD_SETTINGS has for it.
    static void registerClass(HINSTANCE instance);

    // Makes the caps in that window.
    void build(HINSTANCE instance, HWND picture);
    void show(const Shown &shown);
    // The control whose cap has that id, or -1.
    static int controlOf(int id);
    HWND cap(int control) const { return caps_[static_cast<size_t>(control)]; }

private:
    static LRESULT CALLBACK proc(HWND picture, UINT message, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK keys(HWND cap, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR id, DWORD_PTR data);
    // Puts the caps where they belong at the window's present size.
    void layOut();
    void ground(HDC dc) const;
    void draw(const DRAWITEMSTRUCT &item) const;
    void paint(const DRAWITEMSTRUCT &item) const;
    bool go(HWND from, WPARAM key);  // false if it is not a key that goes anywhere

    HWND picture_ = nullptr;
    std::array<HWND, kControls> caps_{};
    KeypadShape shape_{};
    Shown shown_;
};

}  // namespace tl
