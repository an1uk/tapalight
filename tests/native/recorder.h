// A World that only records, and answers as the test has set it.
#pragma once
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "actions/action.h"
#include "tools/tool.h"

namespace {

using namespace tl;

using Log = std::vector<std::string>;

// Where a test says it is: a tool's id, "terminal", "editor", or nothing. Its program is the tool's first, or the one given.
struct Place {
    std::string name;
    std::wstring program;
    Place(const char *n, const wchar_t *p = L"") : name(n), program(p) {}
    operator Front() const {
        const Tool *tool = findTool(name);
        const bool first = program.empty() && tool && tool->app;
        return {tool, name == "terminal", first ? std::wstring(tool->app->programs.front()) : program, name == "editor"};
    }
};
namespace at {
inline const Place none = "", claude = "claude", codex = "codex", terminal = "terminal", editor = "editor";
}

struct Recorder : World {
    Log log;
    Place inFront = at::none;
    unsigned process = 1;                                       // of what is in front
    bool modifier = false;                                      // whether the user holds one
    bool links = true;                                          // whether links open
    bool starts = true;                                         // whether apps can be started
    bool opens = true;                                          // whether targets do
    bool delivers = true;                                       // whether Windows takes the release of a key
    std::set<std::string> open{"claude", "codex", "terminal"};  // what can be brought forward
    std::vector<SessionInfo> all;
    int held = -1;  // the control last said to be held
    bool lentDown = false;                         // whether the keypad holds a key by itself
    bool lentModifier = false;                     // and whether that key is Ctrl, Shift, Alt or Win
    std::pair<const Tool *, double> keypadIn{};  // what lentTo() says
    std::string list;                            // as last shown
    bool dialLent = false;                       // for the list, or for a moment after it went

    void down(const tl::Chord &chord) override { log.push_back("down " + text(chord)); }
    bool up(const tl::Chord &chord) override {
        log.push_back("up " + text(chord));
        return delivers;
    }
    void wheel(int notches, bool ctrl) override {
        log.push_back("wheel " + std::to_string(notches) + (ctrl ? " ctrl" : ""));
    }
    Front front() override { return inFront; }
    unsigned frontProcess() override { return process; }
    bool modifierHeld() override { return modifier || lentModifier; }
    bool openLink(const std::string &uri) override {
        log.push_back("link " + uri);
        return links;
    }
    bool openTarget(const std::string &target) override {
        log.push_back("open " + target);
        return opens;
    }
    bool bringForward(const Tool &tool) override { return forward(std::string(tool.hook->id)); }
    bool bringTerminalForward() override { return forward("terminal"); }
    bool startApp(const Tool &tool) override {
        log.push_back("start " + std::string(tool.hook->id));
        return starts;
    }
    void tell(const std::string &text) override { log.push_back("tell " + text); }
    void lockPc() override { log.push_back("lock"); }
    std::vector<SessionInfo> sessions() override { return all; }
    std::optional<PickerOption> managed;
    std::wstring layout;
    void manageChat(const SessionInfo &, const PickerOption &option) override { managed = option; }
    std::vector<std::wstring> layoutNames() override { return {L"First", L"Second"}; }
    void switchLayout(const std::wstring &name) override { layout = name; }
    void togglePause() override { log.push_back("pause"); }
    void clearFinished() override { log.push_back("clear"); }
    DictationCue cue;
    void holding(int key, DictationCue feedback) override { held = key; cue = feedback; }
    void letGoOfLent() override {
        if (std::exchange(lentDown, false)) log.push_back("let go");
        lentModifier = false;
    }
    std::pair<const Tool *, double> lentTo() override { return keypadIn; }
    // The ids of its rows, and after > that of the chosen one. The same list again is no news.
    void showPicker(const std::optional<PickerView> &view) override {
        std::string now = "list";
        dialLent = view.has_value();
        if (view && !view->options.empty()) {
            now = "options " + std::to_string(view->options.size()) + " > " + std::to_string(view->option);
        } else if (view && !view->rows.empty()) {
            for (const SessionInfo &row : view->rows) now += " " + row.session;
            now += " > " + view->rows.at(view->chosen).session;
        } else {
            now += " closed";
        }
        if (std::exchange(list, now) != now) log.push_back(now);
    }
    Log take() { return std::exchange(log, {}); }

private:
    bool forward(const std::string &name) {
        log.push_back("forward " + name);
        return open.contains(name);
    }
    static std::string text(const tl::Chord &chord) {
        const std::string named = chordText(chord);
        return named.empty() && !chord.keys.empty() ? "vk" + std::to_string(chord.keys[0]) : named;
    }
};

inline Log tapped(const std::string &keys) { return {"down " + keys, "up " + keys}; }

}  // namespace
