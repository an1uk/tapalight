// Turns hook events into one status. No clock, no I/O: time is passed in, in seconds. No rule here
// names a tool.
#pragma once
#include <compare>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tl {

// In priority order: a higher value wins when several sessions differ.
enum class Status { Idle, Running, Done, Failed, Attention };
enum class Reminder { Seen, FiveMinutes, FifteenMinutes, Restore };
enum class ChatSlot { Unassigned, A, B };

// One hook message. Only the allow-listed fields exist, and wrong types read as absent.
struct Event {
    std::string tool, name, session;  // tool is the AI program that sent it
    std::optional<std::string> turn, toolName, toolUseId, agent, source, notification;
    std::vector<std::string> tasks;
    std::string folder, host;  // the last part of the folder it works in, and what the tool's own app calls it
    // Set on a SessionStart whose session may be a short-lived helper: it stays hidden until it
    // proves to be real work.
    bool provisionalHelper = false;
    // Set on a request whose tool may never say that it was refused: its agent going on to something else, later,
    // counts as an answer too.
    bool looseAsk = false;
    // For a request that something other than the user is expected to answer: it is shown only if it is still open
    // after this many seconds.
    double quietFor = 0;
};

// Nothing for anything that is not a usable message. Never throws, short of running out of memory.
std::optional<Event> parseEvent(std::string_view datagram);

// Two requests may appear on the same clock tick. The serial belongs to this board only.
struct Request {
    double shownFrom;
    std::uint64_t serial;
    bool question = false;  // only an explicit question event, never inferred from what the user typed
    std::string toolName = {};  // the operation alone, without its arguments
    double requested = 0;  // original event time, even after a snooze
    auto operator<=>(const Request &) const = default;
};

// A session that has something to show.
struct SessionInfo {
    std::string tool, session;
    Status status;
    double seen;  // when it was last heard from
    double since = 0;  // when it came to that status. A wait began when it was first shown
    double asked = 0;  // of one that waits: when the newest request that shows was first shown
    std::string folder = {}, host = {};  // as Event has them; empty if not known
    std::vector<Request> requests = {};  // all visible requests, not just the newest one used for sorting
    std::uint64_t completion = 0;  // unique to this finished turn, while it is on the board
    std::vector<Request> muted = {};  // still pending. shownFrom is the reminder time, or infinity for Seen
    ChatSlot slot = ChatSlot::Unassigned;
    bool pinned = false;
    bool hasKeyLight = false;  // in Multi-agent, A is on the left and B in the middle
    std::wstring nickname = {};  // local display only, never used as a destination
};

class StatusBoard {
public:
    void forget(std::string_view tool);
    void handle(const Event &e, double now);
    Status sessionStatus(std::string_view tool, std::string_view session, double now) const;
    Status display(double now) const;
    // Every session that is not Idle: the most urgent first, then the one seen last.
    std::vector<SessionInfo> sessions(double now) const;
    // Every "done" or "failed" there is counts as seen from now on.
    void clearFinished(double now);
    // A menu can outlive what it showed. Dismiss only those exact results.
    void dismissFinished(const std::set<std::uint64_t> &completions);
    // Only the request that was on the menu, for as long as it is still pending.
    void remind(std::uint64_t serial, Reminder choice, double now);
    void nickname(const std::string &tool, const std::string &id, std::wstring name, double now);
    // How long "done" or "failed" is shown before it counts as seen. One already seen stays seen.
    void setDoneTimeout(double seconds, double now);

private:
    struct Call {
        std::string id;
        std::optional<std::string> tool, agent;
    };
    struct Ask {
        std::uint64_t serial;
        std::optional<std::string> call, tool, agent;
        double at = 0, shownFrom = 0;
        bool loose = false;  // as Event::looseAsk
        bool question = false;  // answered by ElicitationResult, independently of any tool call
        double mutedUntil = 0;
        double showAt() const { return mutedUntil > shownFrom ? mutedUntil : shownFrom; }
    };
    struct Session {
        Status state = Status::Idle;
        double since = 0, seen = 0;
        std::optional<double> started;
        std::optional<std::string> turn, previous;
        std::set<std::string> stopped;  // ended by Stop; new tool work can reopen
        std::set<std::string> aborted;  // ended by Interrupt; late events ignored
        std::vector<Call> calls;
        std::vector<Ask> pending;
        bool fork = false, proven = false;
        std::optional<Status> endedAs;  // its own turn has ended so, and only sub-agents have worked since:
        std::set<std::string> working;  // these, which have not finished
        bool expired = false;  // its "done" or "failed" counts as seen for good
        std::uint64_t completion = 0;
        std::string folder, host;
        std::wstring nickname;
        std::optional<double> shown;  // when the wait that shows was first shown
        double worked = 0;            // while it waits: since when it works, which shows if no request does
        void set(Status next, double now);
        void agentWorks(const Event &e);  // to be told before the state changes
        void answered(double now);  // some asks have just been taken out of pending
        void place(const Event &e);
        void noteWait(double now);  // to be told before and after each change
        // Of the requests that show, when the first and the newest were first shown.
        std::optional<std::pair<double, double>> asking(double now) const;
    };
    using Key = std::pair<std::string, std::string>;  // tool, session

    void take(Session &s, const Key &key, const Event &e, double now);
    static void end(Session &s, const Event &e, double now);
    Status visible(const Session &s, double now) const;

    std::map<Key, Session> sessions_;
    std::uint64_t nextRequest_ = 0;
    std::uint64_t nextCompletion_ = 0;
    std::map<Key, double> forks_;  // remembered after SessionEnd; when each was last seen
    double doneTimeout_ = 120;
};

}  // namespace tl
