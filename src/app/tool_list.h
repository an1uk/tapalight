// The list of AI tools in the settings window, a row for each: its name, how it is connected, a button to change
// that, and what it cannot report. A child window that scrolls when there are more rows than it has room for.
#pragma once
#include <windows.h>

#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "core/settings.h"

namespace tl {

class ToolList {
public:
    // The kind of window IDD_SETTINGS has for it.
    static void registerClass(HINSTANCE instance);

    // Makes the rows in that window, in the order of the numbers given: places in allTools().
    void build(HINSTANCE instance, HWND list, const std::vector<size_t> &order);
    // The height that shows all rows, or as many as are to be seen at once.
    int wantedHeight() const;
    // Puts the rows where they belong at the window's present size and scale. The same ones stay in sight, above all
    // the one with the focus.
    void layOut();
    // Shows how each tool, in the order of allTools(), is connected, whether it still waits for its user to accept
    // the hooks, and when it was last heard from. True if a button says something else now.
    bool refresh(const std::vector<std::pair<Link, std::string>> &links, const std::vector<std::optional<bool>> &accepted,
                 const std::map<std::string, double> &secondsSinceHeard);
    // The tool whose button has that id. A click on it comes to the window that holds the list, as WM_COMMAND.
    std::optional<size_t> toolOf(int id) const;
    // What screen readers are to call the buttons, which only say "Connect" or "Disconnect".
    std::vector<std::pair<HWND, std::wstring>> buttonNames() const;

private:
    struct Row {
        size_t tool;
        HWND name, state, button, under;  // the last, a second line, is nullptr if there is never anything to say
        int top, bottom;                  // in pixels, from the top of the first row
    };

    static LRESULT CALLBACK proc(HWND list, UINT message, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK keys(HWND button, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR id,
                                 DWORD_PTR data);
    bool message(UINT message, WPARAM wParam);
    bool go(HWND from, WPARAM key);  // false if it is not a key that goes anywhere
    RECT pixels(int x, int y, int width, int height) const;  // from dialog units
    int nameWidth() const;
    void scrollTo(int top);
    void show(const Row &row);

    HWND list_ = nullptr;
    std::vector<Row> rows_;
    int top_ = 0;    // how far it is scrolled, in pixels
    int wheel_ = 0;  // what the wheel has turned that did not come to a pixel yet
};

}  // namespace tl
