// What a key or the dial can do. Each kind of action has its own file, and all.cpp lists them. An action
// reaches the PC only through World.
#pragma once
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "actions/picker.h"
#include "core/chord.h"
#include "core/config.h"
#include "core/keypad_keys.h"
#include "core/status.h"

namespace tl {

struct Tool;
struct Call;

// What is in front: the app of a tool, or a terminal, or neither. An editor is neither: it has terminals and AI chats
// within it, but nothing says which part of it has the focus.
struct Front {
    const Tool *tool = nullptr;
    bool terminal = false;
    std::wstring program = {};  // its file name in lower case, by which it may be the app of other tools too
    bool editor = false;
    explicit operator bool() const { return tool || terminal; }
};

// All an action can reach. The one of the tests and of --simulate only records.
struct World {
    virtual ~World() = default;
    virtual void down(const Chord &chord) = 0;
    // Lets go in reverse order. False if Windows did not take it, as on the lock screen: ask again later.
    virtual bool up(const Chord &chord) = 0;
    virtual void wheel(int notches, bool ctrl) = 0;  // up, or away from the user, is positive
    virtual Front front() = 0;
    virtual unsigned frontProcess() = 0;  // tells one run of an app from the next
    virtual bool modifierHeld() = 0;      // the user holds Ctrl, Shift, Alt or Win, which would join what is sent
    virtual bool openLink(const std::string &uri) = 0;       // only one that begins as a tool's links do
    virtual bool openTarget(const std::string &target) = 0;  // the user's choice: a file, folder, app or web page
    virtual bool bringForward(const Tool &tool) = 0;         // false if its app has no window: it is not started
    virtual bool bringTerminalForward() = 0;                 // false if there is none
    virtual bool startApp(const Tool &tool) = 0;
    virtual void tell(const std::string &text) = 0;  // shows the user a short message, for a moment
    virtual void lockPc() = 0;
    virtual std::vector<SessionInfo> sessions() = 0;
    virtual void manageChat(const SessionInfo &chat, const PickerOption &choice) = 0;
    virtual std::vector<std::wstring> layoutNames() = 0;
    virtual void switchLayout(const std::wstring &name) = 0;
    virtual void togglePause() = 0;
    virtual void clearFinished() = 0;
    // The control whose key is held for an action that is under way, or -1: it is to keep its neutral key meanwhile.
    virtual void holding(int key, DictationCue cue) = 0;
    // Lets go of a key that the keypad itself holds down for an action, as it would join what is sent next.
    virtual void letGoOfLent() = 0;
    // The app in which the keypad itself last had the key that dictates, and when; nullptr if there was none.
    virtual std::pair<const Tool *, double> lentTo() = 0;
    // The open list, to be drawn as it is now; nothing if there is none any more. Until it is nothing the dial is to
    // come to Tapalight, whatever the keypad sends for it otherwise. A list without rows is not drawn.
    virtual void showPicker(const std::optional<PickerView> &view) = 0;
};

// Dictation from the press to the release. If nothing that listens is in front it goes to an app and waits for it. The
// one who runs it calls tick() often while it is active, after looking for the release.
class Dictating {
public:
    // False if nothing that listens is in front, nor open.
    bool press(const Call &call);
    void release(World &world);
    void tick(World &world, double now);  // begins when the app has come, and ends what has run too long
    bool active() const { return stage_ != Stage::Idle; }
    // Stop may arrive inside the shell call that brings an app forward.
    void cancelPending();
    Voice feedback() const;
    // Something it ended has yet to be told so. tick() sees to it, and may be called less often for that.
    bool owes() const { return up_ || !stops_.empty(); }
    bool mayBeDown() const { return up_.has_value(); }  // and that is a key Windows may still hold down

private:
    enum class Stage { Idle, Waiting, Talking };
    // The tap that ends dictation in an app that could not get it yet.
    struct Stop {
        std::wstring program;  // the one it is for, as a tool may have several
        unsigned process;      // and that run of it
        Chord chord;
        std::optional<double> by;  // after which it is given up; counted from the first look
    };

    void begin(World &world);
    bool settle(World &world, double now);
    void stopTapped(World &world);
    std::vector<Stop>::iterator stopFor(const Front &front);
    Front go(World &world) const;

    Stage stage_ = Stage::Idle;
    Front place_;           // where it dictates, or waits to
    Front last_;            // where it last dictated
    bool tapped_ = false;   // one tap started it and another is to end it
    unsigned process_ = 0;  // the one that got the first tap
    Dictation dictation_;   // as it was at the press
    Chord chord_;           // what the press sent
    double pressed_ = 0, repeated_ = 0;
    double lastPressed_ = 0;         // for last_
    std::optional<double> waiting_;  // since when it has looked for the app
    std::optional<double> readyUntil_;  // a second, physical press is needed
    std::optional<Chord> up_;        // a key that may still be down in Windows
    std::vector<Stop> stops_;        // one at most for each program
};

// What the actions remember from one call to the next. Whoever runs them keeps one.
struct Memory {
    Dictating dictating;
    Picker picker;  // an action may open it. Whoever runs them shows it, has the dial move the choice, and closes it
    double acceptAfter = 0;  // ignore Accept presses made before this time, including queued ones
    std::optional<std::pair<std::string, std::string>> session;  // tool and id of the one the dial opened last
    std::optional<std::string> problem;  // why the last action could not be done, for the window to show
    std::optional<std::string> notice;   // why the last press did nothing the user can see, to be told at once
};

enum class Kind { Key, Turn };
enum class Detail { None, Shortcut, TwoShortcuts, Target, Dictation, Tool };  // what the user has to give

struct Call {
    World &world;
    const Binding &binding;
    const tl::Dictation &dictation;
    bool right;  // the way the dial turned
    double now;
    Memory &memory;
    double waited = 0;  // seconds from the press to now, while Tapalight was busy with something else
    double (*clock)() = nullptr;  // after a slow opening. In tests without a clock it is still now
};

// What the keypad's keys depend on.
struct Scene {
    Front front;
    std::vector<SessionInfo> sessions;
    std::vector<ScanCodes> layouts;  // the keyboard layouts there are, the one in use first
};

// What a control is to send by itself.
struct Sent {
    std::optional<Chord> now;     // nothing: its neutral key, for Tapalight to hear
    bool realOnly = false;        // what is in front hears nothing else
    std::vector<Chord> all = {};  // what it may be as another app comes to the front
};

struct Action {
    std::string_view id;  // unique among those of its kind; kept in config.json
    const wchar_t *name, *group;
    Kind kind;
    Detail detail = Detail::None;
    bool (*offers)(const Tool &) = nullptr;  // for Detail::Tool: whether that one can do it. Its id is the value
    // What a plain key is, for the keypad to send. Tapalight does only what it cannot.
    Chord (*keys)(const Binding &, bool right) = nullptr;
    void (*press)(const Call &);  // for a turn, once for each notch
    void (*release)(const Call &) = nullptr;  // nullptr if it has nothing to let go
    const wchar_t *warning = L"";
    Sent (*sent)(const tl::Dictation &, const Scene &) = nullptr;  // if its key depends on the app in front
    const wchar_t *caption = L"";  // what a keycap in the window shows for it; its name if this is empty
    int common = 0;  // its place in the short list of its kind, from 1; 0 if it is only among all the others
    // It may be done while another action is still under way, as while the shell opens something. Its press
    // only looks at what is in front, sends keys and leaves a notice. It has no release, and is not told how
    // long the press waited.
    bool atOnce = false;
};

std::span<const Action *const> allActions();  // in the order shown, those of a group together
// The "own" action if there is none: the control keeps its own function.
const Action &findAction(std::string_view id, Kind kind);
// What the user chose for that control, 0 to 5 in the keypad's own order.
const Binding &bindingOf(const Keys &keys, int key);
const Action &actionOf(const Keys &keys, int key);
KeyWishes wishesFor(const Keys &keys, const Scene &scene = {});
// What the tool offers for this particular chat. Windows may still have no handler for the link.
enum class Destination { Chat, WaitingList, AppOrTerminal };
struct SessionLink {
    Destination destination;
    std::string uri;
};
SessionLink sessionLink(const SessionInfo &session);
// Empty means review must offer a choice, including when waitingOnly finds no waits.
std::string reviewLink(const std::vector<SessionInfo> &sessions, bool waitingOnly = false);
// Goes to that session, and leaves a notice if there is nothing for the user to see of it.
void goTo(const Call &call, const SessionInfo &session);
bool safeSessionId(std::string_view id);  // whether it may go into a link: 1 to 128 of A-Z a-z 0-9 - _
// Whether it may be opened: a whole path, or an http or https address. Never a bare name, which Windows would
// look for in several places, nor any other kind of address.
bool safeTarget(std::string_view target);

inline void tap(World &world, const Chord &chord) {
    world.down(chord);
    world.up(chord);
}

// The press of an action that is a plain key, for when the keypad cannot send it. No key: nothing.
template <Chord (*Keys)(const Binding &, bool)> void sendKeys(const Call &call) {
    if (const Chord chord = Keys(call.binding, call.right); !chord.keys.empty()) tap(call.world, chord);
}

}  // namespace tl
