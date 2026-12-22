// Turns hook events into one status. No clock, no I/O: time is passed in, in seconds. No rule here
// names a tool.
#pragma once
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

// One hook message. Only the allow-listed fields exist, and wrong types read as absent.
struct Event {
    std::string tool, name, session;  // tool is the AI program that sent it
    std::optional<std::string> turn, toolName, toolUseId, agent, source, notification;
    std::vector<std::string> tasks;
    // Set on a SessionStart whose session may be a short-lived helper: it stays hidden until it
    // proves to be real work.
    bool provisionalHelper = false;
};

// Nothing for anything that is not a usable message. Never throws, short of running out of memory.
std::optional<Event> parseEvent(std::string_view datagram);

// A session that has something to show.
struct SessionInfo {
    std::string tool, session;
    Status status;
    double seen;  // when it was last heard from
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
    // How long "done" or "failed" is shown before it counts as seen. One already seen stays seen.
    void setDoneTimeout(double seconds, double now);

private:
    struct Call {
        std::string id;
        std::optional<std::string> tool, agent;
    };
    struct Ask {
        std::optional<std::string> call, tool, agent;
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
        bool expired = false;  // its "done" or "failed" counts as seen for good

        void set(Status next, double now);
    };
    using Key = std::pair<std::string, std::string>;  // tool, session

    static void end(Session &s, const Event &e, double now);
    Status visible(const Session &s, double now) const;

    std::map<Key, Session> sessions_;
    std::map<Key, double> forks_;  // remembered after SessionEnd; when each was last seen
    double doneTimeout_ = 120;
};

}  // namespace tl
