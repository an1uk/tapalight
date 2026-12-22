// Going to the AI sessions, dictating to them and stopping them, and the lights that show them.
#include <windows.h>

#include <algorithm>
#include <iterator>

#include "actions/action.h"

namespace tl {

namespace {

constexpr const wchar_t *kGroup = L"AI";
constexpr double kWaitForApp = 2;     // seconds for the app to come to the front
constexpr double kLongestTalk = 300;  // seconds after which a held key is let go
constexpr double kRepeat = 0.03;      // seconds between the repeats of a held key
constexpr double kStopOwed = 60;      // seconds; the tap would start a Codex that has stopped by itself since

App appOf(std::string_view tool) {
    return tool == "claude" ? App::Claude : tool == "codex" ? App::Codex : App::None;
}

// Returns the app now on its way to the front, if any.
App bringAny(World &world, std::initializer_list<App> apps) {
    for (const App app : apps)
        if (app != App::None && world.bringForward(app)) return app;
    return App::None;
}

// Opens the session by its link, or else its app, or else the terminal it must be in.
App openSession(World &world, const SessionInfo &session) {
    const App app = appOf(session.tool);
    // Claude has no link to one session, only to those that wait for the user.
    std::string link;
    if (app == App::Codex && safeSessionId(session.session)) link = "codex://threads/" + session.session;
    if (app == App::Claude && session.status == Status::Attention) link = "claude://code/needs-input";
    if (!link.empty() && world.openLink(link)) return app;
    return bringAny(world, {app, App::Terminal});
}

// The session to go to first. One that is done comes before one that failed, unlike in the lights.
std::optional<SessionInfo> mostPressing(const std::vector<SessionInfo> &sessions) {
    for (const Status status : {Status::Attention, Status::Done, Status::Failed, Status::Running})
        for (const SessionInfo &session : sessions)
            if (session.status == status) return session;
    return std::nullopt;
}

void attention(const Call &call) {
    if (const auto session = mostPressing(call.world.sessions())) openSession(call.world, *session);
}

void stop(const Call &call) {
    if (call.world.front() != App::None) tap(call.world, {{VK_ESCAPE}});
}

template <App Wanted> void openApp(const Call &call) {
    if (!call.world.bringForward(Wanted)) call.world.startApp(Wanted);
}

// The links of both apps' documentation. No text goes with them.
void newClaude(const Call &call) {
    if (!call.world.openLink("claude://code/new")) call.world.bringForward(App::Claude);
}
void newCodex(const Call &call) {
    if (!call.world.openLink("codex://threads/new")) call.world.bringForward(App::Codex);
}

void pauseLights(const Call &call) { call.world.togglePause(); }
void clearLights(const Call &call) { call.world.clearFinished(); }

// To the next or previous session by tool and id, from the last one opened, which may be gone by now.
void stepSessions(const Call &call) {
    auto all = call.world.sessions();
    if (all.empty()) return;
    const auto key = [](const SessionInfo &s) { return std::pair(s.tool, s.session); };
    std::ranges::sort(all, {}, key);
    auto &last = call.memory.session;
    auto next = call.right ? all.begin() : std::prev(all.end());
    if (last && call.right) {
        next = std::ranges::upper_bound(all, *last, {}, key);
        if (next == all.end()) next = all.begin();
    } else if (last) {
        next = std::ranges::lower_bound(all, *last, {}, key);
        next = std::prev(next == all.begin() ? all.end() : next);
    }
    last = key(*next);
    openSession(call.world, *next);
}

void startDictating(const Call &call) { call.memory.dictating.press(call.world, call.dictation, call.now); }
void stopDictating(const Call &call) { call.memory.dictating.release(call.world); }

constexpr Action kActions[] = {
    {.id = "ai-attention", .name = L"Go to the session that needs you", .group = kGroup, .kind = Kind::Key,
     .press = attention},
    {.id = "ai-dictate", .name = L"Dictate (hold to talk)", .group = kGroup, .kind = Kind::Key,
     .detail = Detail::Dictation, .press = startDictating, .release = stopDictating},
    {.id = "ai-stop", .name = L"Stop", .group = kGroup, .kind = Kind::Key, .press = stop},
    {.id = "ai-claude", .name = L"Open Claude", .group = kGroup, .kind = Kind::Key, .press = openApp<App::Claude>},
    {.id = "ai-codex", .name = L"Open Codex", .group = kGroup, .kind = Kind::Key, .press = openApp<App::Codex>},
    {.id = "ai-new-claude", .name = L"New Claude session", .group = kGroup, .kind = Kind::Key, .press = newClaude},
    {.id = "ai-new-codex", .name = L"New Codex session", .group = kGroup, .kind = Kind::Key, .press = newCodex},
    {.id = "lights-pause", .name = L"Pause the lights", .group = kGroup, .kind = Kind::Key, .press = pauseLights},
    {.id = "lights-clear", .name = L"Clear a finished light", .group = kGroup, .kind = Kind::Key,
     .press = clearLights},
    {.id = "sessions", .name = L"Step through the AI sessions", .group = kGroup, .kind = Kind::Turn,
     .press = stepSessions},
};

}  // namespace

namespace ai { extern constinit const std::span<const Action> actions{kActions}; }

bool safeSessionId(std::string_view id) {
    return !id.empty() && id.size() <= 128 && std::ranges::all_of(id, [](char c) {
        return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
    });
}

void Dictating::press(World &world, const Dictation &dictation, double now) {
    release(world);  // a press that is still on has lost its release
    stage_ = Stage::Waiting;  // so that a Codex that is still listening is not stopped only to be started again
    const bool settled = settle(world, now);
    stage_ = Stage::Idle;
    if (!settled) return;
    dictation_ = dictation;
    pressed_ = repeated_ = now;
    app_ = world.front();
    if (app_ != App::None) return begin(world);
    app_ = go(world);
    if (app_ != App::None) stage_ = Stage::Waiting;
    waiting_.reset();  // from the first tick, as opening the app may have taken a while
}

void Dictating::release(World &world) {
    if (stage_ == Stage::Talking) {
        if (app_ != App::Codex) {
            if (!world.up(chord_)) up_ = chord_;
        } else {
            stop_ = chord_;
            stopBy_.reset();
            stopCodex(world);
        }
    }
    stage_ = Stage::Idle;
}

// Sends the tap that is owed, if it will be heard as what it is. The same tap starts a Codex that is not listening.
void Dictating::stopCodex(World &world) {
    if (!stop_ || world.front() != App::Codex) return;  // in another app it would do something else
    if (world.frontProcess() != codex_) stop_.reset();
    else if (!world.modifierHeld()) tap(world, *std::exchange(stop_, std::nullopt));
}

// Ends what release() could not. False while a key may still be down, when nothing else must begin.
bool Dictating::settle(World &world, double now) {
    if (up_ && world.up(*up_)) up_.reset();
    if (stop_ && !stopBy_) stopBy_ = now + kStopOwed;
    if (stop_ && now > *stopBy_) stop_.reset();
    if (stage_ == Stage::Idle && !up_) stopCodex(world);
    return !up_;
}

void Dictating::tick(World &world, double now) {
    const double elapsed = now - pressed_;
    const bool settled = stage_ == Stage::Talking || settle(world, now);
    if (stage_ == Stage::Waiting) {
        if (!waiting_) waiting_ = now;
        if (now - *waiting_ > kWaitForApp) stage_ = Stage::Idle;
        else if (settled && world.front() == app_) begin(world);
        repeated_ = now;
    } else if (stage_ == Stage::Talking && elapsed >= kLongestTalk) {
        release(world);
    } else if (stage_ == Stage::Talking && app_ == App::Terminal && now - repeated_ >= kRepeat) {
        // Claude Code knows a held key by its repeats, and Windows makes none for a key sent by a program.
        repeated_ = now;
        if (world.front() == app_) world.down(chord_);
    }
}

// Claude and a terminal listen while the key is held; Codex starts at one tap and stops at the next.
void Dictating::begin(World &world) {
    stage_ = Stage::Idle;
    const auto chord = parseChord(app_ == App::Claude  ? dictation_.claude
                                  : app_ == App::Codex ? dictation_.codex
                                                       : dictation_.terminal);
    // Never Enter: it would send the message, or approve something unread.
    if (!chord || std::ranges::find(chord->keys, VK_RETURN) != chord->keys.end()) return;
    chord_ = *chord;
    last_ = app_;
    stage_ = Stage::Talking;
    if (app_ != App::Codex) return world.down(chord_);
    const unsigned process = world.frontProcess();
    const auto owed = std::exchange(stop_, std::nullopt);
    if (owed && process == codex_) chord_ = *owed;  // it is listening already
    else tap(world, chord_);
    codex_ = process;
}

// Goes to the app the user chose for when none is in front, and returns it; None if it is not there.
App Dictating::go(World &world) const {
    if (dictation_.where == "claude") return bringAny(world, {App::Claude});
    if (dictation_.where == "codex") return bringAny(world, {App::Codex});
    const auto sessions = world.sessions();
    if (dictation_.where == "last") {
        const auto latest = std::ranges::max_element(sessions, {}, &SessionInfo::seen);
        if (latest != sessions.end()) return bringAny(world, {appOf(latest->tool), App::Terminal});
    } else if (const auto session = mostPressing(sessions)) {
        return openSession(world, *session);
    }
    // Nothing to tell by: the app dictated to before, or else whichever is there.
    if (last_ != App::None) return bringAny(world, {last_});
    return bringAny(world, {App::Claude, App::Codex});
}

}  // namespace tl
