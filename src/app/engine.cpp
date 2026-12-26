#include "app/engine.h"

#include <winsock2.h>
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <future>
#include <limits>
#include <mutex>
#include <set>
#include <utility>
#include <vector>

#include "actions/action.h"
#include "core/alerts.h"
#include "core/key_keeper.h"
#include "tools/tool.h"

namespace tl {
namespace {

constexpr double kEverySecond = 1, kKeypadCheck = 3, kOwedCheck = 10, kQuiet = 60;
constexpr double kKeysCheck = 30, kNever = std::numeric_limits<double>::infinity();
constexpr double kKeyPoll = 0.02;     // while a key that is down holds up a change
constexpr double kDevicePause = 0.2;  // Windows tells of one change many times over
constexpr double kReview = 300;       // a tool's own reviewer has long answered by then; Codex's gives up after 90 s
constexpr double kSettling = 5;       // a keypad just plugged in may take this long to answer
constexpr auto kAnswer = std::chrono::seconds(8);
constexpr size_t kMostWaiting = 1000;  // events beyond this are a flood, and are dropped

// Monotonic: changing the clock must not freeze rechecks or timeouts.
double seconds() { return static_cast<double>(GetTickCount64()) / 1000.0; }

}  // namespace

struct Engine::State {
    // The engine thread's alone, once it runs.
    StatusBoard board;
    LightingStore store;
    KeypadLights lights;
    Controller controller;
    KeyKeeper keeper;
    std::shared_ptr<Desk> desk;
    Keys keys;  // what the user chose for them
    int holding = -1;
    bool watching = false, picking = false;
    std::pair<const Tool *, double> lentTo{};
    Alerts alerts;
    AlertWhen alertWhen = AlertWhen::Off;
    std::function<Keypad()> check;
    std::function<void()> changed;
    std::function<bool(const Tool &)> reviewsItself;  // the listening thread's alone
    std::optional<Keypad> keypad;
    std::optional<std::string> configProblem, owedProblem;
    double previewEnd = 0, quietUntil = 0, nextCheck = 0, owedChecked = 0;
    double keysDue = 0, deviceChanged = -kNever;
    bool asleep = false, windowOpen = false, owed = false;

    // Shared, under the mutex.
    std::mutex mutex;
    std::condition_variable wake;
    std::deque<std::function<void()>> urgent, work;  // urgent: sleep, wake, sign-out, stop
    bool stopping = false;
    Snapshot published;
    std::map<std::string, double> heard;
    std::set<std::uint64_t> toTell;  // request serials for takeAlerts()

    SOCKET socket = INVALID_SOCKET;

    State(const std::filesystem::path &data, Connect connect, std::shared_ptr<Desk> d)
        : store(data), lights(store), controller(board, lights, connect), keeper(data, std::move(connect), d),
          desk(std::move(d)) {}

    ~State() { closeSocket(); }

    void closeSocket() {
        if (socket != INVALID_SOCKET) closesocket(socket);
        socket = INVALID_SOCKET;
    }

    void apply(const Config &config) {
        controller.setLooks(config.looks);
        board.setDoneTimeout(config.clearMinutes * 60.0, seconds());
        alertWhen = config.alert;
        if (config.keys == keys) return;
        keys = config.keys;
        keysSoon(0);
    }

    void keysSoon(double pause) { keysDue = std::max(quietUntil, std::min(keysDue, seconds() + pause)); }

    // Both, whether or not the other can be: false if either is still owed.
    bool restore() {
        const bool lightsBack = controller.restore(), keysBack = keeper.keep({});
        keeper.finish();
        return lightsBack && keysBack;
    }

    KeyWishes wishesNow() {
        KeyWishes wishes = wishesFor(keys);
        if (!anyWish(wishes)) return wishes;  // and nobody need be asked
        const Front front = desk->front();
        wishes = wishesFor(keys, {front, board.sessions(seconds()), desk->layouts()});
        for (int key = 0; key < kKeys; key++) {
            if (front.tool && actionOf(keys, key).sent && wishes[key].now != neutralKey(key))
                lentTo = {front.tool, seconds()};
            wishes[key].shown = watching && !wishes[key].keys.empty();
        }
        for (const Control control : {Control::Press, Control::TurnLeft, Control::TurnRight}) {
            const int key = static_cast<int>(control);
            KeyWish &wish = wishes[key];
            if (!picking || wish.keys.empty()) continue;
            if (std::ranges::find(wish.keys, neutralKey(key)) == wish.keys.end()) wish.keys.push_back(neutralKey(key));
            wish.now = neutralKey(key);
            wish.realOnly = false;
        }
        // What Tapalight is sending meanwhile would end with the key it is held by.
        if (holding >= 0 && !wishes[holding].realOnly && !wishes[holding].keys.empty())
            wishes[holding].now = neutralKey(holding);
        return wishes;
    }

    // All of them when that is due, and at once those that are to be different.
    void tendKeys() {
        if (asleep || seconds() < quietUntil) return;
        const KeyWishes wishes = wishesNow();
        const bool due = seconds() >= keysDue;
        if (!due && (!keeper.changes(wishes) || keeper.failed())) return keeper.waitNoMore();
        if (keeper.shouldWait(wishes, seconds())) return;
        const bool kept = keeper.keep(wishes, due);
        const double now = seconds();
        if (kept && !due) return;
        if (!kept) keysDue = now + (now - deviceChanged < kSettling ? 1 : kOwedCheck);
        else keysDue = anyWish(wishes) ? now + kKeysCheck : kNever;
    }

    // Urgent work goes ahead of what is already waiting, and keeps its own order.
    bool post(std::function<void()> action, bool first = false) {
        {
            const std::lock_guard lock(mutex);
            if (stopping) return false;
            (first ? urgent : work).push_back(std::move(action));
        }
        wake.notify_one();
        return true;
    }

    // As post(), for what the datagrams say: a flood of them must not grow without end or hold up the lights.
    void postEvent(std::function<void()> action) {
        {
            const std::lock_guard lock(mutex);
            if (stopping || work.size() >= kMostWaiting) return;
            work.push_back(std::move(action));
        }
        wake.notify_one();
    }

    void step() {
        const double now = seconds();
        controller.tick(now);
        keeper.letGoOwed();
        tendKeys();
        if (windowOpen && !asleep && now >= quietUntil && now >= nextCheck) {
            nextCheck = now + kKeypadCheck;
            keypad = check();
        }
    }

    // Nothing says where a chat runs that its app has not given an id: it may be in the app, a terminal or an editor.
    std::vector<std::uint64_t> lookForWaits(const std::vector<SessionInfo> &sessions, double now) {
        if (asleep) return {};
        std::optional<Front> front;
        return alerts.look(sessions, now, alertWhen, [&](const SessionInfo &session) {
            if (!front) front = desk->front();
            return (front->tool && front->tool->hook->id == session.tool) ||
                   (session.host.empty() && (front->terminal || front->editor));
        }, controller.paused());
    }

    void publish() {
        const double at = seconds();
        auto sessions = board.sessions(at);
        const auto waited = lookForWaits(sessions, at);
        {
            const std::lock_guard lock(mutex);
            published.keys = keys;
            published.keysTaken = keeper.taken();
            published.keysProblem = keeper.problem();
            published.keysNews = keeper.news();
            published.sessions = std::move(sessions);
            // A chat can still be waiting after the request we meant to tell of was answered.
            if (!toTell.empty()) {
                std::set<std::uint64_t> pending;
                for (const auto &session : published.sessions)
                    for (const auto &request : session.requests)
                        if (toTell.contains(request.serial)) pending.insert(request.serial);
                toTell.swap(pending);
            }
            toTell.insert(waited.begin(), waited.end());
            published.lentTo = lentTo;
            published.lent.clear();
            for (int key = 0; key < kKeys; key++)
                if (const auto &lent = keeper.lent(key); lent && lent != neutralKey(key))
                    published.lent.push_back(*lent);
        }
        const std::optional<std::string> problem = controller.problem();
        const double now = seconds();
        // painted() reads files and may write them, so it is asked when the problem changes and then rarely.
        if (!problem) {
            owed = false;
            owedProblem.reset();
        } else if (problem != owedProblem || now - owedChecked >= kOwedCheck) {
            owed = lights.painted();
            owedProblem = problem;
            owedChecked = now;
        }
        const std::lock_guard lock(mutex);
        published.shown = controller.shown();
        published.paused = controller.paused();
        published.restoreOwed = owed;
        published.problem = problem ? problem : configProblem;
        published.keypad = keypad;
    }

    // The app must stay up, or a status colour is left on the keypad.
    void iterate(const std::function<void()> &action) {
        try {
            if (action) action();
            step();
            publish();
        } catch (const std::exception &e) {
            const std::lock_guard lock(mutex);
            published.problem = e.what();
        }
        if (changed) changed();
    }

    void run() {
        for (;;) {
            std::function<void()> action;
            {
                std::unique_lock lock(mutex);
                double wait = kEverySecond;  // and sooner, to end a preview on time
                const double now = seconds(), left = previewEnd - now;
                if (left > -0.05) wait = std::clamp(left + 0.02, 0.02, kEverySecond);
                if (!asleep) wait = std::clamp(keysDue - now + 0.02, 0.02, wait);
                // A light of a sweep is due. Only this thread touches the controller.
                if (!asleep) wait = std::clamp(controller.due() - now, 0.005, wait);
                if (keeper.waiting()) wait = std::min(wait, kKeyPoll);
                wake.wait_for(lock, std::chrono::duration<double>(wait),
                              [&] { return stopping || !urgent.empty() || !work.empty(); });
                auto &next = urgent.empty() ? work : urgent;
                if (!next.empty()) {
                    action = std::move(next.front());
                    next.pop_front();
                } else if (stopping) {
                    return;
                }
            }
            iterate(action);
        }
    }

    void listen(SOCKET from) {
        std::vector<char> buffer(65536);
        for (;;) {
            const int length = recv(from, buffer.data(), static_cast<int>(buffer.size()), 0);
            if (length == SOCKET_ERROR) {
                const int error = WSAGetLastError();
                {
                    const std::lock_guard lock(mutex);
                    if (stopping) return;
                }
                if (error != WSAEMSGSIZE) Sleep(100);  // an oversized datagram is simply dropped
                continue;
            }
            try {
                auto event = readEvent(std::string_view(buffer.data(), static_cast<size_t>(length)));
                if (!event) continue;
                if (event->name == "PermissionRequest" && reviewsItself)
                    if (const Tool *tool = findTool(event->tool); tool && reviewsItself(*tool))
                        event->quietFor = kReview;
                postEvent([this, event = std::move(*event)] {
                    const double now = seconds();
                    board.handle(event, now);
                    if (!findTool(event.tool)) return;
                    const std::lock_guard lock(mutex);
                    heard[event.tool] = now;
                });
            } catch (const std::exception &) {
                // out of memory for one message: drop it
            }
        }
    }
};

Engine::Engine(int port, std::filesystem::path data, Connect connect, std::shared_ptr<Desk> desk,
               std::function<Keypad()> check, std::function<void()> changed,
               std::function<bool(const Tool &)> reviewsItself)
    : state_(std::make_shared<State>(data, std::move(connect), std::move(desk))) {
    state_->check = std::move(check);
    state_->changed = std::move(changed);
    state_->reviewsItself = std::move(reviewsItself);

    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) throw PortTaken("Windows networking is not available.");
    state_->socket = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    sockaddr_in at{};
    at.sin_family = AF_INET;
    at.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    at.sin_port = htons(static_cast<u_short>(port));
    if (state_->socket == INVALID_SOCKET || port < 0 || port > 65535 ||
        bind(state_->socket, reinterpret_cast<sockaddr *>(&at), sizeof at) != 0)
        throw PortTaken("Tapalight cannot listen on port " + std::to_string(port) +
                        "; another program or Windows user has it.");

    // Before the first tick or restore: a damaged lighting file is judged against these looks.
    std::string problem;
    config_ = loadConfig(data, &problem);
    state_->apply(config_);
    if (!problem.empty()) state_->configProblem = problem;
}

Engine::~Engine() {
    if (thread_.joinable()) stop();
}

void Engine::start() {
    thread_ = std::thread([state = state_] { state->run(); });
    listener_ = std::thread([state = state_, from = state_->socket] { state->listen(from); });
}

void Engine::setPaused(bool paused) {
    state_->post([state = state_.get(), paused] { state->controller.setPaused(paused); });
}

void Engine::forget(std::string tool) {
    state_->post([state = state_.get(), tool = std::move(tool)] {
        state->board.forget(tool);
        const std::lock_guard lock(state->mutex);
        state->heard.erase(tool);
    });
}

void Engine::clearFinished() {
    state_->post([state = state_.get()] { state->board.clearFinished(seconds()); });
}

std::vector<SessionInfo> Engine::takeAlerts() {
    const std::lock_guard lock(state_->mutex);
    std::vector<SessionInfo> waiting;
    if (state_->toTell.empty()) return waiting;
    for (const auto &session : state_->published.sessions)
        if (std::ranges::any_of(session.requests, [&](const Request &r) { return state_->toTell.contains(r.serial); }))
            waiting.push_back(session);  // Windows gets one summary of the chats in this batch
    state_->toTell.clear();
    return waiting;
}

void Engine::deviceChanged() {
    state_->post([state = state_.get()] {
        state->deviceChanged = seconds();
        state->keysSoon(kDevicePause);
    });
}

void Engine::frontChanged() {
    state_->post([] {});  // each step looks at what is in front by then
}

void Engine::setHolding(int key) {
    state_->post([state = state_.get(), key] { state->holding = key; });
}

void Engine::letGoOfLent() {
    for (const KeypadKey &key : snapshot().lent) state_->desk->letGo(key);
}

void Engine::setWatching(bool watching) {
    state_->post([state = state_.get(), watching] { state->watching = watching; });
}

void Engine::setPicking(bool picking) {
    state_->post([state = state_.get(), picking] { state->picking = picking; });
}

void Engine::setConfig(const Config &config) {
    state_->post([state = state_.get(), config] { state->apply(config); });
}

void Engine::preview(Status status) {
    state_->post([state = state_.get(), status] {
        const double now = seconds();
        state->controller.preview(status, now);
        state->previewEnd = now + state->controller.previewTime(status);
    });
}

void Engine::setWindowOpen(bool open) {
    state_->post([state = state_.get(), open] {
        state->windowOpen = open;
        state->nextCheck = 0;
        if (!open) state->keypad.reset();
    });
}

Snapshot Engine::snapshot() {
    const double now = seconds();
    const std::lock_guard lock(state_->mutex);
    Snapshot snapshot = state_->published;
    for (const auto &[tool, at] : state_->heard) snapshot.secondsSinceHeard[tool] = std::max(0.0, now - at);
    return snapshot;
}

namespace {

// Runs the action on the engine thread and waits, for a limited time, until it and its snapshot are done.
template <class State>
bool call(const std::shared_ptr<State> &state, std::function<void()> action) {
    auto done = std::make_shared<std::promise<void>>();
    auto finished = done->get_future();
    if (!state->post([raw = state.get(), action = std::move(action), done] {
            action();
            raw->publish();
            done->set_value();
        }, true))
        return false;
    return finished.wait_for(kAnswer) == std::future_status::ready;
}

}  // namespace

void Engine::sleep() {
    if (!thread_.joinable()) return;
    call(state_, [state = state_.get()] {
        state->asleep = true;
        state->controller.suspend();  // which does not restore by itself
        state->restore();
    });
}

void Engine::wake() {
    // As urgent as sleep(), so that the two are never taken out of turn.
    state_->post([state = state_.get()] {
        state->asleep = false;
        state->controller.resume();
        state->keysSoon(0);
    }, true);
}

void Engine::endingSession() {
    if (!thread_.joinable()) return;
    call(state_, [state = state_.get()] {
        state->quietUntil = seconds() + kQuiet;
        state->controller.quietUntil(state->quietUntil);
        state->keysDue = state->quietUntil;
        state->restore();
    });
}

bool Engine::stop() {
    if (restored_) return *restored_;
    if (!thread_.joinable()) return false;
    auto restored = std::make_shared<std::atomic<bool>>(false);
    const bool answered = call(state_, [state = state_.get(), restored] {
        *restored = state->restore();
        state->asleep = true;
        state->controller.suspend();
    });
    {
        const std::lock_guard lock(state_->mutex);
        state_->stopping = true;
    }
    state_->wake.notify_one();
    state_->closeSocket();  // ends the listener's wait
    if (listener_.joinable()) listener_.join();
    // A thread stuck in the keypad's driver is left behind; it holds the state it needs.
    if (thread_.joinable()) {
        if (answered)
            thread_.join();
        else
            thread_.detach();
    }
    restored_ = answered && *restored;
    return *restored_;
}

}  // namespace tl
