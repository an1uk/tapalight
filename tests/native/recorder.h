// A World that only records, and answers as the test has set it.
#pragma once
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "actions/action.h"

namespace {

using namespace tl;

using Log = std::vector<std::string>;

inline const char *appName(App app) {
    switch (app) {
        case App::Claude: return "claude";
        case App::Codex: return "codex";
        case App::Terminal: return "terminal";
        case App::None: break;
    }
    return "none";
}

struct Recorder : World {
    Log log;
    App inFront = App::None;
    unsigned process = 1;                                       // of what is in front
    bool modifier = false;                                      // whether the user holds one
    bool links = true;                                          // whether links open
    bool opens = true;                                          // whether targets do
    bool delivers = true;                                       // whether Windows takes the release of a key
    std::set<App> open{App::Claude, App::Codex, App::Terminal};  // what can be brought forward
    std::vector<SessionInfo> all;

    void down(const tl::Chord &chord) override { log.push_back("down " + text(chord)); }
    bool up(const tl::Chord &chord) override {
        log.push_back("up " + text(chord));
        return delivers;
    }
    void wheel(int notches, bool ctrl) override {
        log.push_back("wheel " + std::to_string(notches) + (ctrl ? " ctrl" : ""));
    }
    App front() override { return inFront; }
    unsigned frontProcess() override { return process; }
    bool modifierHeld() override { return modifier; }
    bool openLink(const std::string &uri) override {
        log.push_back("link " + uri);
        return links;
    }
    bool openTarget(const std::string &target) override {
        log.push_back("open " + target);
        return opens;
    }
    bool bringForward(App app) override {
        log.push_back(std::string("forward ") + appName(app));
        return open.contains(app);
    }
    bool startApp(App app) override {
        log.push_back(std::string("start ") + appName(app));
        return true;
    }
    void lockPc() override { log.push_back("lock"); }
    std::vector<SessionInfo> sessions() override { return all; }
    void togglePause() override { log.push_back("pause"); }
    void clearFinished() override { log.push_back("clear"); }

    Log take() { return std::exchange(log, {}); }

private:
    static std::string text(const tl::Chord &chord) {
        const std::string named = chordText(chord);
        return named.empty() && !chord.keys.empty() ? "vk" + std::to_string(chord.keys[0]) : named;
    }
};

inline Log tapped(const std::string &keys) { return {"down " + keys, "up " + keys}; }

}  // namespace
