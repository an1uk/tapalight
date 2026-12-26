#include "core/status.h"

#include <algorithm>
#include <limits>

#include "core/json.h"

namespace tl {

namespace {

constexpr double StaleTimeout = 1800;      // a running turn with no open call and no events
constexpr double ForkHide = 15;            // helper forks are gone within seconds
constexpr double WaitTimeout = 8 * 3600;   // waiting for you, or in a long command, is normally silent
constexpr double Together = 10;            // commands an agent sends at once start within this of each other
constexpr size_t MostKept = 500;           // sessions, and forks: far beyond real use, so a flood cannot grow them

// Makes room for one more by dropping the one seen longest ago.
template <class Map, class Seen> void makeRoom(Map &map, Seen seen) {
    if (map.size() < MostKept) return;
    map.erase(std::min_element(map.begin(), map.end(),
                               [&](const auto &a, const auto &b) { return seen(a.second) < seen(b.second); }));
}

}  // namespace

std::optional<Event> parseEvent(std::string_view datagram) {
    auto root = parseJson(datagram);
    if (!root || root->kind != Json::Kind::Object) return std::nullopt;

    const auto text = [&](std::string_view name) -> std::optional<std::string> {
        const Json *value = root->find(name);
        if (value && value->kind == Json::Kind::String) return value->text;
        return std::nullopt;
    };

    Event e;
    e.tool = text("app").value_or("");
    e.name = text("hook_event_name").value_or("");
    e.session = text("session_id").value_or("");
    if (e.tool.empty() || e.name.empty() || e.session.empty()) return std::nullopt;

    e.turn = text("turn_id");
    if (!e.turn) e.turn = text("prompt_id");
    e.toolName = text("tool_name");
    e.toolUseId = text("tool_use_id");
    e.agent = text("agent_id");
    e.source = text("source");
    e.notification = text("notification_type");
    e.folder = text("folder").value_or("");
    e.host = text("host").value_or("");
    if (const Json *tasks = root->find("background_tasks"); tasks && tasks->kind == Json::Kind::Array)
        for (const Json &task : tasks->items)
            if (task.kind == Json::Kind::String) e.tasks.push_back(task.text);
    return e;
}

void StatusBoard::Session::set(Status next, double now) {
    if (next != state) {
        if (next == Status::Attention) worked = since;
        state = next;
        since = now;
        expired = false;
        completion = 0;
    }
    if (next != Status::Attention) pending.clear();
}

void StatusBoard::Session::agentWorks(const Event &e) {
    const bool ended = state == Status::Idle || state == Status::Done || state == Status::Failed;
    if (!e.agent) {
        endedAs.reset();
    } else if (ended && turn) {  // without a turn it is not known what the chat itself is at
        endedAs = state;
        working.clear();
    }
    if (endedAs) working.insert(*e.agent);
}

void StatusBoard::Session::answered(double now) {
    if (state == Status::Attention && pending.empty()) set(Status::Running, now);
}

// Where it works and what its app calls it. The folder may change with a prompt; what a tool or a sub-agent does
// elsewhere does not move it. Any program on this PC can send a message, so what no hook of ours sends is not kept.
void StatusBoard::Session::place(const Event &e) {
    const auto fits = [](const std::string &text) {
        return !text.empty() && text.size() <= 255 && std::ranges::none_of(text, [](char c) {
            return static_cast<unsigned char>(c) < 0x20 || c == 0x7F || c == '/' || c == '\\';
        });
    };
    if (fits(e.host)) host = e.host;
    if (!e.agent && fits(e.folder) && (folder.empty() || e.name == "SessionStart" || e.name == "UserPromptSubmit"))
        folder = e.folder;
}

std::optional<std::pair<double, double>> StatusBoard::Session::asking(double now) const {
    std::optional<std::pair<double, double>> all;
    if (state != Status::Attention) return all;
    for (const Ask &ask : pending) {
        const double at = ask.showAt();
        if (now < at) continue;
        if (!all) all.emplace(at, at);
        all->first = std::min(all->first, at);
        all->second = std::max(all->second, at);
    }
    return all;
}

void StatusBoard::Session::noteWait(double now) {
    const auto asks = asking(now);
    if (asks && !shown) shown = asks->first;
    if (!asks && shown) {
        shown.reset();
        worked = now;
    }
}

void StatusBoard::forget(std::string_view tool) {
    std::erase_if(sessions_, [&](const auto &entry) { return entry.first.first == tool; });
}

void StatusBoard::nickname(const std::string &tool, const std::string &id, std::wstring name, double now) {
    const auto found = sessions_.find({tool, id});
    if (found != sessions_.end() && visible(found->second, now) != Status::Idle)
        found->second.nickname = std::move(name);
}

void StatusBoard::remind(std::uint64_t serial, Reminder choice, double now) {
    for (auto &[key, session] : sessions_) {
        const auto ask = std::ranges::find(session.pending, serial, &Ask::serial);
        if (ask == session.pending.end() || now < ask->shownFrom) continue;
        if (choice == Reminder::Restore && now >= ask->mutedUntil) return;
        session.noteWait(now);
        switch (choice) {
            case Reminder::Seen: ask->mutedUntil = std::numeric_limits<double>::infinity(); break;
            case Reminder::FiveMinutes: ask->mutedUntil = now + 5 * 60; break;
            case Reminder::FifteenMinutes: ask->mutedUntil = now + 15 * 60; break;
            case Reminder::Restore: ask->mutedUntil = now; break;
        }
        session.noteWait(now);
        return;
    }
}

void StatusBoard::handle(const Event &e, double now) {
    const Key key{e.tool, e.session};
    auto found = sessions_.find(key);

    if (e.name == "SessionEnd") {
        // Claude sends one right after SessionStart when it resumes a session.
        if (found != sessions_.end() && !(found->second.started && now - *found->second.started < 1))
            sessions_.erase(found);
        return;
    }
    if (found == sessions_.end()) {
        makeRoom(sessions_, [](const Session &s) { return s.seen; });
        found = sessions_.try_emplace(key).first;
        found->second.since = now;
        found->second.fork = forks_.contains(key);
    }
    Session &s = found->second;
    s.seen = now;
    if (s.fork) {
        if (const auto fork = forks_.find(key); fork != forks_.end()) fork->second = now;
    }
    s.place(e);
    s.noteWait(now);
    take(s, key, e, now);
    if (!s.completion && (s.state == Status::Done || s.state == Status::Failed)) s.completion = ++nextCompletion_;
    s.noteWait(now);
}

void StatusBoard::take(Session &s, const Key &key, const Event &e, double now) {
    const auto &turn = e.turn;
    if (e.name == "SessionStart") {
        if (e.source != "compact") s.started = now;
        if (e.provisionalHelper) {
            if (!forks_.contains(key)) makeRoom(forks_, [](double seen) { return seen; });
            forks_[key] = now;
            s.fork = true;
        }
        return;
    }
    if (e.name == "UserPromptSubmit") {
        s.previous = s.turn;
        s.turn = turn;
        if (turn) {
            s.stopped.erase(*turn);
            s.aborted.erase(*turn);
        }
        s.calls.clear();
        s.pending.clear();
        s.endedAs.reset();
        s.set(Status::Running, now);
        s.since = now;
        return;
    }
    if (turn && s.aborted.contains(*turn)) return;

    if (e.name == "PreToolUse" || e.name == "PermissionRequest" || e.name == "Elicitation") {
        if (turn) s.stopped.erase(*turn);
        s.proven = true;
        s.agentWorks(e);
        if (s.state == Status::Idle || s.state == Status::Done || s.state == Status::Failed) {
            if (turn) s.turn = turn;
            s.set(Status::Running, now);
        }
        if (e.name == "PreToolUse") {
            std::erase_if(s.pending, [&](const Ask &p) {
                if (!p.loose || p.agent != e.agent || now - p.at < Together) return false;
                std::erase_if(s.calls, [&](const Call &c) { return c.id == p.call; });
                return true;
            });
            s.answered(now);
            if (e.toolUseId) {
                std::erase_if(s.calls, [&](const Call &c) { return c.id == *e.toolUseId; });
                s.calls.push_back({*e.toolUseId, e.toolName, e.agent});
            }
        } else if (e.name == "Elicitation") {
            s.pending.push_back({++nextRequest_, e.toolUseId, e.toolName, e.agent, now, now + e.quietFor, false, true});
            s.set(Status::Attention, now);
        } else {
            // A request can arrive after a later call to the same tool, or without our seeing its PreToolUse.
            auto call = e.toolUseId;
            if (!call) {
                const auto match = std::find_if(s.calls.rbegin(), s.calls.rend(), [&](const Call &c) {
                    return c.tool == e.toolName && c.agent == e.agent &&
                           std::none_of(s.pending.begin(), s.pending.end(), [&](const Ask &p) {
                               return !p.question && p.call == c.id;
                           });
                });
                if (match != s.calls.rend()) call = match->id;
            }
            s.pending.push_back({++nextRequest_, call, e.toolName, e.agent, now, now + e.quietFor, e.looseAsk});
            s.set(Status::Attention, now);
        }
        return;
    }
    if (turn && s.stopped.contains(*turn)) return;

    if (e.name == "Notification") {
        if ((e.notification == "permission_prompt" || e.notification == "elicitation_dialog") &&
            s.state == Status::Running) {
            s.pending.push_back({++nextRequest_, e.toolUseId, {}, e.agent, now, now, false,
                                 e.notification == "elicitation_dialog"});
            s.set(Status::Attention, now);
        }
    } else if (e.name == "PostToolUse" || e.name == "PostToolUseFailure" || e.name == "PermissionDenied" ||
               e.name == "PostToolBatch") {
        std::erase_if(s.calls, [&](const Call &c) { return c.id == e.toolUseId; });
        s.agentWorks(e);
        if (s.state == Status::Idle) {  // started listening part-way through a turn
            if (turn) s.turn = turn;
            s.set(Status::Running, now);
        } else if (s.state == Status::Attention && e.name != "PostToolBatch") {
            std::erase_if(s.pending, [&](const Ask &p) {
                if (p.question) return false;
                return p.call ? p.call == e.toolUseId : !p.tool || (p.tool == e.toolName && p.agent == e.agent);
            });
            s.answered(now);
        }
    } else if (e.name == "SubagentStop") {
        if (e.agent) {  // whatever it asked or ran is over
            std::erase_if(s.calls, [&](const Call &c) { return c.agent == e.agent; });
            std::erase_if(s.pending, [&](const Ask &p) { return p.agent == e.agent; });
            s.answered(now);
            s.working.erase(*e.agent);
            if (s.endedAs && s.state == Status::Running && s.working.empty()) {
                s.set(*s.endedAs, now);
                s.endedAs.reset();
            }
        }
    } else if (e.name == "ElicitationResult") {
        // Without a call id, answer just the oldest question from this agent.
        const auto question = std::ranges::find_if(s.pending, [&](const Ask &p) {
            return p.question && p.agent == e.agent && (!e.toolUseId || p.call == e.toolUseId);
        });
        if (question != s.pending.end()) s.pending.erase(question);
        s.answered(now);
    } else if (e.name == "Stop" || e.name == "StopFailure" || e.name == "Interrupt") {
        end(s, e, now);
    }
}

void StatusBoard::end(Session &s, const Event &e, double now) {
    auto &ended = e.name == "Interrupt" ? s.aborted : s.stopped;
    if (e.turn && e.turn == s.previous && e.turn != s.turn) {
        ended.insert(*e.turn);  // arrived after the next prompt
        return;
    }
    // A dev server left running (shell, monitor) must not block "done"; a subagent must.
    if (e.name == "Stop" && std::any_of(e.tasks.begin(), e.tasks.end(), [](const std::string &task) {
            return task != "shell" && task != "monitor";
        })) {
        std::erase_if(s.pending, [](const Ask &p) { return !p.agent; });  // a subagent may still be asking
        if (s.pending.empty()) s.set(Status::Running, now);
        return;
    }
    if (e.name == "Stop") s.proven = true;
    s.endedAs.reset();
    // We may have missed the new prompt. A distinct turn finishing in the same state is a new result too.
    // A repeated Stop with this turn id was already filtered out in take().
    if (e.turn && s.completion) {
        s.since = now;
        s.expired = false;
        s.completion = 0;
    }
    // s.turn may be that of a sub-agent, which goes on.
    if (const auto &turn = e.turn ? e.turn : s.turn) ended.insert(*turn);
    s.calls.clear();
    s.set(e.name == "Stop" ? Status::Done : e.name == "StopFailure" ? Status::Failed : Status::Idle, now);
}

void StatusBoard::setDoneTimeout(double seconds, double now) {
    for (auto &[key, s] : sessions_)
        if ((s.state == Status::Done || s.state == Status::Failed) && now - s.since > doneTimeout_) s.expired = true;
    doneTimeout_ = seconds;
}

Status StatusBoard::visible(const Session &s, double now) const {
    if ((s.state == Status::Done || s.state == Status::Failed) && (s.expired || now - s.since > doneTimeout_))
        return Status::Idle;
    if (s.state == Status::Running || s.state == Status::Attention) {
        const double limit = s.state == Status::Attention || !s.calls.empty() ? WaitTimeout : StaleTimeout;
        if (now - s.seen > limit) return Status::Idle;
    }
    if (s.state == Status::Attention &&
        std::all_of(s.pending.begin(), s.pending.end(), [&](const Ask &p) { return now < p.showAt(); }))
        return Status::Running;
    if (s.fork && s.state == Status::Running && !s.proven && now - s.since <= ForkHide) return Status::Idle;
    return s.state;
}

Status StatusBoard::sessionStatus(std::string_view tool, std::string_view session, double now) const {
    const auto found = sessions_.find(Key{tool, session});
    return found == sessions_.end() ? Status::Idle : visible(found->second, now);
}

Status StatusBoard::display(double now) const {
    Status highest = Status::Idle;
    for (const auto &[key, session] : sessions_) highest = std::max(highest, visible(session, now));
    return highest;
}

std::vector<SessionInfo> StatusBoard::sessions(double now) const {
    std::vector<SessionInfo> all;
    for (const auto &[key, session] : sessions_) {
        const Status status = visible(session, now);
        if (status == Status::Idle) continue;
        const auto asks = session.asking(now);
        const double since = asks                                 ? session.shown.value_or(asks->first)
                             : session.state == Status::Attention ? session.worked
                                                                  : session.since;
        all.push_back({key.first, key.second, status, session.seen, since, asks ? asks->second : 0, session.folder,
                       session.host});
        all.back().completion = session.completion;
        all.back().nickname = session.nickname;
        for (const Ask &ask : session.pending) {
            if (now < ask.shownFrom) continue;  // still giving the tool a chance to answer itself
            auto &list = now < ask.mutedUntil ? all.back().muted : all.back().requests;
            list.push_back({ask.showAt(), ask.serial, ask.question, ask.tool.value_or(""), ask.at});
        }
    }
    std::stable_sort(all.begin(), all.end(), [](const SessionInfo &a, const SessionInfo &b) {
        return a.status != b.status ? a.status > b.status : a.seen > b.seen;
    });
    return all;
}

void StatusBoard::clearFinished(double) {
    for (auto &[key, s] : sessions_)
        if (s.state == Status::Done || s.state == Status::Failed) s.expired = true;
}

void StatusBoard::dismissFinished(const std::set<std::uint64_t> &completions) {
    for (auto &[key, s] : sessions_)
        if (s.completion && completions.contains(s.completion)) s.expired = true;
}

}  // namespace tl
