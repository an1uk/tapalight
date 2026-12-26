// Takes the neutral keys the keypad sends and does the action the user chose for each.
#pragma once
#include <windows.h>

#include <functional>
#include <future>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <thread>

#include "actions/action.h"

namespace tl {

// The hotkeys. Those of the tests and of --simulate take nothing. Keys are controls, 0 to 5.
struct Grabber {
    virtual ~Grabber() = default;
    virtual bool grab(int key) = 0;  // false if another program has it
    virtual void letGo(int key) = 0;
    virtual bool held(int key) = 0;
};

// What to do for each key, and what is still held. One thread owns it. Times are in seconds, from a clock that
// never goes back.
class Bindings {
public:
    Bindings(World &world, Grabber &grabber, double (*clock)() = nullptr)
        : world_(world), grabber_(grabber), clock_(clock) {}

    // Takes the keys of the controls that are both in taken (bits) and have an action. If the user has chosen anew, or
    // the control that is held is no longer in taken, it lets go of what is held first. Tries again for a key it could
    // not have.
    void set(const Keys &keys, unsigned taken);
    void pressed(int key, double now, double waited = 0);  // waited: how long the press lay unseen
    // A press that comes while pressed() is still doing another action. Done at once if its action may be,
    // apart from what the other action holds and has to say. Any other press is ignored.
    void pressedMeanwhile(int key, double now);
    // Explicit navigation from the tray, independent of the current keypad layout.
    void visit(const SessionInfo &shown, bool waitingOnly, double now);
    void tick(double now);  // finds the release, and ends what has run too long; call it often while busy()
    void releaseAll();  // and closes the list
    bool busy() const { return held_ || dialDown_ || memory_.dictating.active(); }
    bool owing() const { return memory_.dictating.owes(); }  // a release is to be tried again, by tick()
    bool ready() const { return memory_.dictating.feedback() == Voice::Ready; }
    bool choosing() const { return memory_.picker.isOpen(); }  // the list is open, and tick() keeps it up to date
    bool showing() const { return shown_; }  // or it is still to be taken away, or the dial to be given back, by tick()
    bool mayBeDown() const { return memory_.dictating.mayBeDown(); }  // it is of a key that may still be down
    std::optional<std::string> problem() const;
    // While set, presses are shown to it and not acted on.
    void setObserver(std::function<void(int key)> seen);

private:
    struct Held {
        int key;
        const Action *action;
        Binding binding;  // both as they were at the press
        Dictation dictation;
    };

    World &world_;
    Grabber &grabber_;
    double (*clock_)();
    Keys keys_;
    unsigned taken_ = 0, grabbed_ = 0, refused_ = 0;
    Memory memory_;
    std::optional<Held> held_;  // one at most: only dictation holds anything
    std::optional<double> dialDown_;  // a tap chooses on release. A hold opens the options
    bool shown_ = false;             // the list was shown, and has not been taken away since
    // For a moment after the list went, or could not come, a press of the dial does nothing: it was probably meant for
    // the list, and its own action may approve something.
    struct Linger {
        std::optional<double> since;  // from the next tick() if nothing: it only comes once the chosen chat was opened
        bool turns;  // whether a turn does nothing either
        std::string why;  // what a press is told
    };
    std::optional<Linger> linger_;
    std::function<void(int)> seen_;
    int told_ = -1;  // what World::holding() was last told
    int dictationKey_ = -1;
    DictationCue cue_;
    std::map<std::string, double> said_;  // what the user was told, and when last. There are few such texts

    void letGo();
    void showList(double now);
    std::optional<SessionInfo> closeForNow(std::optional<double> since, bool turns);
    void hide();
    std::optional<SessionInfo> closeList();
    bool usesList(int key, double now);
    void selectFromList(int key, double now);
    void tellHeld();
    void tellWhy(const Memory &memory, double now);
};

// The thread that owns the hotkeys and does the actions: opening something may take a while. Its window, of
// class "Tapalight.Keys", gets WM_HOTKEY with the control's number.
class Hands {
public:
    // Both are used on that thread only. The window is the one the hotkeys are to report to.
    Hands(std::shared_ptr<World> world, std::function<std::unique_ptr<Grabber>(HWND)> makeGrabber);
    ~Hands() { stop(); }

    // As Bindings::set(). Does not wait, and costs little if nothing has changed.
    void set(const Keys &keys, unsigned taken);
    void visit(const SessionInfo &shown, bool waitingOnly);
    // Lets go of what is held. Returns when that is done, or after 1 s.
    void releaseAll();
    // Lets go of everything, for good. Waits as releaseAll() does.
    void stop();
    std::optional<std::string> problem();
    // seen is called on that thread, and must not wait for another. nullptr ends it.
    void setObserver(std::function<void(int key)> seen);

private:
    struct State;
    static void run(const std::shared_ptr<State> &state);
    static LRESULT CALLBACK proc(HWND window, UINT message, WPARAM wParam, LPARAM lParam);

    std::shared_ptr<State> state_;  // the thread holds it too, so that one that is stuck can be left behind
    std::thread thread_;
    std::future<void> ended_;
};

}  // namespace tl
