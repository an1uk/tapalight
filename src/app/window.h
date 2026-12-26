// The settings window, and the model it shares with the tray. Used by the window thread alone.
#pragma once
#include <windows.h>

#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "app/connections.h"
#include "app/engine.h"
#include "app/hands.h"
#include "app/keys_page.h"
#include "app/tool_list.h"

namespace tl {

// What is shown beside the engine's snapshot: the configuration, each tool's connection and what the
// last thing the user did could not do.
class Model {
public:
    // open opens a web page or a link of a tool's own app, and is false if it could not.
    Model(Engine &engine, Hands &hands, Connections &connections, std::filesystem::path data,
          std::function<bool(const std::string &)> open);

    Engine &engine;
    Hands &hands;
    Connections &connections;
    Config config;
    std::vector<std::pair<Link, std::string>> links;  // in the order of allTools()
    // Whether the user of each has accepted the hooks there: Connections::accepted. Only looked for while the settings
    // window, which shows it, is open.
    std::vector<std::optional<bool>> accepted;
    bool windowOpen = false;
    std::string actionProblem;
    const std::function<bool(const std::string &)> open;

    // Reads the settings files again unless that was done less than age milliseconds ago.
    void readLinks(ULONGLONG age = 0);
    // What is wrong with the lights and the keys.
    std::vector<std::string> problems(const Snapshot &snapshot) const;
    // What the tray reports: the first of those, else a tool's. The window shows them all, and actionProblem.
    std::optional<std::string> problem(const Snapshot &snapshot) const;
    // Applies config and stores it. A failure becomes actionProblem.
    void configChanged();
    // Runs an action; what it throws becomes actionProblem. True if it threw nothing.
    bool attempt(const std::function<void()> &action);

private:
    std::filesystem::path data_;
    std::optional<ULONGLONG> linksRead_;
};

class SettingsWindow {
public:
    // changed() is called after the user has done something the tray may need to show.
    SettingsWindow(HINSTANCE instance, Model &model, std::function<void()> changed);

    // Makes the window, or brings the one there is to the front.
    void open();
    void close();
    HWND handle() const { return dialog_; }
    void refresh(const Snapshot &snapshot);
    void layoutChanged() { keys_.layoutChanged(); }

private:
    static INT_PTR CALLBACK proc(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam);
    INT_PTR message(UINT message, WPARAM wParam, LPARAM lParam);
    void build();
    // Gives the box of problems the height it needs, or what the screen has room for.
    void fitHeight();
    void loadIcons(UINT dpi);
    // Tells screen readers which button is which of those that all say "Try", "Connect" or "...".
    void nameButtons(bool name);
    void showPage(int page);
    // False for what its page shows only at times.
    bool shownOnItsPage(int id) const;
    // Lets the keys page watch the keypad while it is in front, and only then.
    void watchKeys();
    void showProblems(const std::wstring &text);
    // Takes what is typed in the minutes box, if it is a number and a new one.
    void commitMinutes();
    void fill();
    void command(int id, int code);
    void toggle(size_t tool);
    // The menu under a colour: the colours of the list, and the colour dialog for any other.
    void colourMenu(size_t look);
    void chooseColour(size_t look);
    void setColour(size_t look, COLORREF colour);
    void drawColour(const DRAWITEMSTRUCT &item);
    HWND item(int id) const { return GetDlgItem(dialog_, id); }
    void changedByUser();

    HINSTANCE instance_;
    Model &model_;
    std::function<void()> changed_;
    HWND dialog_ = nullptr;
    HICON icons_[2] = {};
    ToolList tools_;
    KeysPage keys_;
    bool keysShown_ = false;  // the page
    int page_ = 0;
    bool front_ = false;      // this window, or a dialog of it, is the one in use
    bool filling_ = false;
    COLORREF custom_[16] = {};
};

}  // namespace tl
