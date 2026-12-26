// One thread owns the status board, the controller and the keypad; everything else posts work to it.
// A second thread only reads datagrams and posts what they say.
#pragma once
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "actions/action.h"
#include "app/hid_port.h"
#include "core/config.h"
#include "core/controller.h"
#include "core/key_keeper.h"

namespace tl {

// The UDP port could not be had.
struct PortTaken : std::runtime_error {
    using std::runtime_error::runtime_error;
};

struct Snapshot {
    Status shown = Status::Idle;
    bool paused = false;
    std::optional<double> resumeAt;
    Voice voice = Voice::Off;
    bool restoreOwed = false;  // a status colour may be on the keypad and could not be removed
    std::optional<std::string> problem;
    std::optional<Keypad> keypad;  // only while the window is open
    std::map<std::string, double> secondsSinceHeard;  // by tool id
    unsigned keysTaken = 0;  // the controls, as bits, whose neutral key is for Hands to hear
    Keys keys;               // what the user chose for them, as of keysTaken
    std::vector<std::wstring> layoutNames;
    std::optional<std::string> keysProblem;
    std::optional<std::string> keysNews;  // to tell once, as KeyKeeper::news()
    std::vector<SessionInfo> sessions;  // the most urgent first
    std::vector<KeypadKey> lent;        // what the keypad sends for the actions by itself, neutral keys left out
    std::pair<const Tool *, double> lentTo{};  // as World has it
};

// What the engine sees of the PC. The one of the tests and of --simulate is pretended. down() and letGo() are called on
// other threads too.
struct Desk : Keyboard {
    virtual Front front() = 0;
    virtual std::vector<ScanCodes> layouts() = 0;  // the one in use first
};

class Engine {
public:
    // Listens on 127.0.0.1:port and reads config.json from the data folder. Throws PortTaken.
    // changed() is called on the engine thread after anything that may have changed the snapshot; it must
    // not wait for the thread that owns this object.
    // reviewsItself() is called on a thread of the engine's own for each request for permission: whether that tool
    // answers those itself.
    Engine(int port, std::filesystem::path data, Connect connect, std::shared_ptr<Desk> desk,
           std::function<Keypad()> check, std::function<void()> changed,
           std::function<bool(const Tool &)> reviewsItself = {});
    ~Engine();

    void start();
    // As read from config.json when this was made.
    const Config &loadedConfig() const { return config_; }
    void setPaused(bool paused);
    void pauseFor(double seconds);
    void forget(std::string tool);
    void clearFinished();
    void dismissFinished(std::set<std::uint64_t> completions);
    void remind(std::uint64_t serial, Reminder choice);
    void pin(ChatSlot slot, const SessionInfo &session, bool pinned);
    void nickname(const SessionInfo &session, std::wstring name);
    // From the hotkey thread to the settings owner, which rechecks the name and saves the choice.
    void requestLayout(std::wstring name);
    std::optional<std::wstring> takeLayout();
    // The chats that have come to wait and that the user is to be told of, once: those that still wait.
    std::vector<SessionInfo> takeAlerts();
    // Windows says that some device has come or gone: looks at the keypad's keys soon.
    void deviceChanged();
    // Another app may be in front: lends each control what it is to send there.
    void frontChanged();
    // As World::holding().
    void setHolding(int key, DictationCue cue = {});
    // As World has it. On the calling thread.
    void letGoOfLent();
    // Keys pressed are only to be seen: what the keypad would send for an action is held back meanwhile.
    void setWatching(bool watching);
    // The list is open: the dial's own controls that have an action come to Tapalight, to choose from it.
    void setPicking(bool picking);
    // Before sleep: restores the lights and keys, and touches neither until wake(). Returns when restored, or
    // after 8 s.
    void sleep();
    void wake();
    // Sign-out or shutdown may still be cancelled, so quiet only for a while. Waits as sleep() does.
    void endingSession();
    // Restores and stops. False if a status colour or a lent key may still be there. Waits as sleep() does.
    bool stop();
    void setConfig(const Config &config);
    void preview(Status status);
    void setWindowOpen(bool open);
    Snapshot snapshot();

private:
    struct State;
    Config config_;
    std::shared_ptr<State> state_;  // the threads hold it too, so one that is stuck can be left behind
    std::thread thread_, listener_;
    std::optional<bool> restored_;  // set by stop()
};

}  // namespace tl
