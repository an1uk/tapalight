// Going to the AI sessions, dictating to them and stopping them, and the lights that show them.
#include <windows.h>

#include <algorithm>
#include <iterator>

#include "actions/action.h"
#include "tools/tool.h"

namespace tl {

namespace {

constexpr const wchar_t *kGroup = L"AI";
constexpr double kWaitForApp = 2;     // seconds for the app to come to the front
constexpr double kLongestTalk = 300;  // seconds after which a held key is let go
constexpr double kRepeat = 0.03;      // seconds between the repeats of a held key
constexpr double kStopOwed = 60;      // seconds; the tap would start an app that has stopped by itself since

// Whether that is where it is to be. Tools may share an app, which is then said to be the first one's.
bool isAt(const Front &front, const Front &wanted) {
    return wanted.tool ? runsAs(*wanted.tool, front.program) : wanted.terminal && front.terminal;
}

// These return what is now on its way to the front, if anything.
Front bringApp(World &world, const Tool *tool) {
    return tool && tool->app && world.bringForward(*tool) ? Front{tool} : Front{};
}
Front bringTerminal(World &world) { return {nullptr, world.bringTerminalForward()}; }
Front bringAppOrTerminal(World &world, const Tool *tool) {
    const Front app = bringApp(world, tool);
    return app ? app : bringTerminal(world);
}

// Opens the session by its link, or else its app, or else the terminal it must be in.
Front openSession(World &world, const SessionInfo &session) {
    const Tool *tool = findTool(session.tool);
    if (const AiApp *app = tool ? tool->app : nullptr) {
        std::string link;
        if (app->sessionLink && safeSessionId(session.session)) link = app->sessionLink + session.session;
        else if (app->waitingLink && session.status == Status::Attention) link = app->waitingLink;
        if (!link.empty() && world.openLink(link)) return {tool};
    }
    return bringAppOrTerminal(world, tool);
}

// The session to go to first. One that is done comes before one that failed, unlike in the lights.
std::optional<SessionInfo> mostPressing(const std::vector<SessionInfo> &sessions) {
    for (const Status status : {Status::Attention, Status::Done, Status::Failed, Status::Running})
        for (const SessionInfo &session : sessions)
            if (session.status == status) return session;
    return std::nullopt;
}

// Whose key of that kind a terminal is to get: the tool heard from last, of those that have one.
const Tool *toolInTerminal(const std::vector<SessionInfo> &sessions,
                           const char *Tool::*key = &Tool::terminalDictation) {
    const Tool *best = nullptr;
    double seen = 0;
    for (const SessionInfo &session : sessions) {
        const Tool *tool = findTool(session.tool);
        if (!tool || !(tool->*key) || (best && session.seen <= seen)) continue;
        best = tool;
        seen = session.seen;
    }
    if (best) return best;
    const auto all = allTools();
    const auto first = std::ranges::find_if(all, [&](const Tool *tool) { return tool->*key != nullptr; });
    return first == all.end() ? nullptr : *first;
}

// The tool whose shortcut dictates there, or nullptr.
const Tool *listener(const std::vector<SessionInfo> &sessions, const Front &place) {
    if (place.terminal) return toolInTerminal(sessions);
    // Its tool may have another program too, which is in front now and where nothing listens.
    const bool listens = place.program.empty() || std::ranges::any_of(allTools(), [&](const Tool *tool) {
        return ownDictation(*tool, false) && runsAs(*tool, place.program);
    });
    return place.tool && listens ? dictationOwner(*place.tool) : nullptr;
}

// The shortcut that dictates to that tool, if it can be used. Never Enter: it would send the message, or approve
// something unread.
std::optional<Chord> dictationKey(const Dictation &dictation, const Tool *tool, bool inTerminal) {
    auto chord = parseChord(tool ? shortcutOf(dictation, *tool, inTerminal) : "");
    if (chord && std::ranges::find(chord->keys, VK_RETURN) != chord->keys.end()) chord.reset();
    return chord;
}

bool isHeld(const Tool &tool, bool inTerminal) { return inTerminal || tool.app->listening == Listening::Held; }

// Whether what listens there would ignore a key that Tapalight sends.
bool hearsRealKeysOnly(const Tool *listener, const Front &place) {
    return listener && !place.terminal && listener->app->realKeyOnly;
}

// The keypad sends a key that is held. Where a tap starts dictation and another ends it, only Tapalight can.
Sent sentToDictate(const Dictation &dictation, const Scene &scene) {
    Sent sent;
    for (const Tool *tool : allTools())
        for (const bool inTerminal : {false, true})
            if (ownDictation(*tool, inTerminal) && isHeld(*tool, inTerminal))
                if (const auto chord = dictationKey(dictation, tool, inTerminal)) sent.all.push_back(*chord);
    const Tool *tool = listener(scene.sessions, scene.front);
    if (tool && isHeld(*tool, scene.front.terminal)) sent.now = dictationKey(dictation, tool, scene.front.terminal);
    sent.realOnly = hearsRealKeysOnly(tool, scene.front);
    return sent;
}

void attention(const Call &call) {
    if (const auto session = mostPressing(call.world.sessions())) openSession(call.world, *session);
}

void stop(const Call &call) {
    if (call.world.front()) tap(call.world, {{VK_ESCAPE}});
}

// One Enter for each press, and from Tapalight: a key that the keypad sends repeats while it is held, and would
// approve one thing after another.
void accept(const Call &call) {
    if (call.world.front()) tap(call.world, {{VK_RETURN}});
}

// Both do nothing for a tool that this version does not know, or that has no app.
bool hasApp(const Tool &tool) { return tool.app != nullptr; }
void openApp(const Call &call) {
    const Tool *tool = findTool(call.binding.value);
    if (tool && tool->app && !call.world.bringForward(*tool)) call.world.startApp(*tool);
}

bool hasNewLink(const Tool &tool) { return tool.app && tool.app->newLink; }
void newSession(const Call &call) {  // no text goes with the link
    const Tool *tool = findTool(call.binding.value);
    if (tool && hasNewLink(*tool) && !call.world.openLink(tool->app->newLink)) call.world.bringForward(*tool);
}

// The key is the tool's own, and one for each press: held, it would run through the modes. Never Enter.
void mode(const Call &call) {
    const Front front = call.world.front();
    const char *key = nullptr;
    if (front.terminal) {
        if (const Tool *tool = toolInTerminal(call.world.sessions(), &Tool::modeKey)) key = tool->modeKey;
    } else if (front.tool && front.tool->app) {
        key = front.tool->app->modeKey;
    }
    const auto chord = parseChord(key ? key : "");
    if (chord && std::ranges::find(chord->keys, VK_RETURN) == chord->keys.end()) tap(call.world, *chord);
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
    {.id = "ai-accept", .name = L"Accept or send (Enter)", .group = kGroup, .kind = Kind::Key, .press = accept,
     .warning = L"Accept presses Enter, in an AI app or a terminal only. Read what it approves.",
     .caption = L"Accept", .common = 1},
    {.id = "ai-stop", .name = L"Stop or reject (Esc)", .group = kGroup, .kind = Kind::Key, .press = stop,
     .caption = L"Stop", .common = 2},
    {.id = "ai-dictate", .name = L"Dictate (hold to talk)", .group = kGroup, .kind = Kind::Key,
     .detail = Detail::Dictation, .press = startDictating, .release = stopDictating, .sent = sentToDictate,
     .caption = L"Dictate", .common = 3},
    {.id = "ai-attention", .name = L"Go to the session that needs you", .group = kGroup, .kind = Kind::Key,
     .press = attention, .caption = L"Go to session", .common = 4},
    {.id = "ai-mode", .name = L"Switch mode", .group = kGroup, .kind = Kind::Key, .press = mode, .caption = L"Mode",
     .common = 5},
    {.id = "ai-open", .name = L"Open an AI app", .group = kGroup, .kind = Kind::Key, .detail = Detail::Tool,
     .offers = hasApp, .press = openApp},
    {.id = "ai-new", .name = L"New AI session", .group = kGroup, .kind = Kind::Key, .detail = Detail::Tool,
     .offers = hasNewLink, .press = newSession},
    {.id = "lights-pause", .name = L"Pause the lights", .group = kGroup, .kind = Kind::Key, .press = pauseLights,
     .caption = L"Pause lights"},
    {.id = "lights-clear", .name = L"Clear a finished light", .group = kGroup, .kind = Kind::Key,
     .press = clearLights, .caption = L"Clear light"},
    {.id = "sessions", .name = L"Step through the AI sessions", .group = kGroup, .kind = Kind::Turn,
     .press = stepSessions, .caption = L"Sessions", .common = 2},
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
    stage_ = Stage::Waiting;  // so that an app that is still listening is not stopped only to be started again
    const bool settled = settle(world, now);
    stage_ = Stage::Idle;
    if (!settled) return;
    dictation_ = dictation;
    pressed_ = repeated_ = now;
    place_ = world.front();
    if (listener(world.sessions(), place_)) return begin(world);
    place_ = go(world);
    if (hearsRealKeysOnly(listener({}, place_), place_)) {  // the next press is the keypad's own
        last_ = place_;
        lastPressed_ = now;
    } else if (place_) {
        stage_ = Stage::Waiting;
    }
    waiting_.reset();  // from the first tick, as opening the app may have taken a while
}

void Dictating::release(World &world) {
    if (stage_ == Stage::Talking) {
        if (!tapped_) {
            if (!world.up(chord_)) up_ = chord_;
        } else {
            stops_.push_back({place_.program, process_, chord_, std::nullopt});
            stopTapped(world);
        }
    }
    stage_ = Stage::Idle;
}

std::vector<Dictating::Stop>::iterator Dictating::stopFor(const Front &front) {
    return std::ranges::find_if(stops_, [&](const Stop &stop) { return stop.program == front.program; });
}

// Sends the tap that is owed, if it will be heard as what it is. The same tap starts an app that is not listening.
void Dictating::stopTapped(World &world) {
    if (stops_.empty()) return;
    const auto stop = stopFor(world.front());
    if (stop == stops_.end()) return;  // in another app it would do something else
    const bool restarted = world.frontProcess() != stop->process;
    if (!restarted && world.modifierHeld()) return;
    const Chord chord = stop->chord;
    stops_.erase(stop);
    if (!restarted) tap(world, chord);
}

// Ends what release() could not. False while a key may still be down, when nothing else must begin.
bool Dictating::settle(World &world, double now) {
    if (up_ && world.up(*up_)) up_.reset();
    for (Stop &stop : stops_)
        if (!stop.by) stop.by = now + kStopOwed;
    std::erase_if(stops_, [&](const Stop &stop) { return now > *stop.by; });
    if (stage_ == Stage::Idle && !up_) stopTapped(world);
    return !up_;
}

void Dictating::tick(World &world, double now) {
    const double elapsed = now - pressed_;
    const bool settled = stage_ == Stage::Talking || settle(world, now);
    if (stage_ == Stage::Waiting) {
        if (!waiting_) waiting_ = now;
        const Front front = world.front();
        if (now - *waiting_ > kWaitForApp) {
            stage_ = Stage::Idle;
        } else if (settled && isAt(front, place_)) {
            place_.program = front.program;
            begin(world);
        }
        repeated_ = now;
    } else if (stage_ == Stage::Talking && elapsed >= kLongestTalk) {
        release(world);
    } else if (stage_ == Stage::Talking && place_.terminal && now - repeated_ >= kRepeat) {
        // A tool there knows a held key by its repeats, and Windows makes none for a key sent by a program.
        repeated_ = now;
        if (isAt(world.front(), place_)) world.down(chord_);
    }
}

void Dictating::begin(World &world) {
    stage_ = Stage::Idle;
    const Tool *tool = listener(world.sessions(), place_);
    const auto chord = dictationKey(dictation_, tool, place_.terminal);
    if (!chord || hearsRealKeysOnly(tool, place_)) return;
    chord_ = *chord;
    last_ = place_;
    lastPressed_ = pressed_;
    stage_ = Stage::Talking;
    tapped_ = !isHeld(*tool, place_.terminal);
    if (!tapped_) return world.down(chord_);
    process_ = world.frontProcess();
    const auto owed = stopFor(place_);
    const bool listening = owed != stops_.end() && owed->process == process_;
    if (listening) chord_ = owed->chord;
    if (owed != stops_.end()) stops_.erase(owed);
    if (!listening) tap(world, chord_);
}

// Goes where the user chose for when no AI app is in front, and returns that; nothing if it is not there.
Front Dictating::go(World &world) const {
    if (const Tool *tool = findTool(dictation_.where)) return bringApp(world, tool);
    const auto sessions = world.sessions();
    if (dictation_.where == "last") {
        const auto latest = std::ranges::max_element(sessions, {}, &SessionInfo::seen);
        if (latest != sessions.end()) return bringAppOrTerminal(world, findTool(latest->tool));
    } else if (const auto session = mostPressing(sessions)) {
        return openSession(world, *session);
    }
    // Nothing to tell by: the app dictated to before, or else whichever is there.
    if (const auto [tool, at] = world.lentTo(); tool && (!last_ || at > lastPressed_))
        if (const Front app = bringApp(world, tool)) return app;  // it may be closed by now
    if (last_) return last_.terminal ? bringTerminal(world) : bringApp(world, last_.tool);
    for (const Tool *tool : allTools())
        if (ownDictation(*tool, false))
            if (const Front app = bringApp(world, tool)) return app;
    return {};
}

}  // namespace tl
