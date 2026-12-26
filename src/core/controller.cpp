#include "core/controller.h"

#include <exception>
#include <limits>

namespace tl {
namespace {

// The lights from left to right: left key, middle key, right key, dial. And the path there and back.
constexpr int kLeftToRight[kLeds] = {2, 1, 0, 3};
constexpr int kThereAndBack[] = {2, 1, 0, 3, 0, 1};
constexpr int kPathLength = static_cast<int>(std::size(kThereAndBack));
constexpr Look kReady{kStaticMode, 0, 255, 255}, kTalking{kPulseMode, 0, 255, 255}, kReturn{kStaticMode, 255, 128, 0};
constexpr Look kStop{kStaticMode, 255, 0, 0};

// What the keypad may be found showing: a sweeping light also shows its look without the sweep, or is dark.
std::vector<Look> each(const Looks &looks) {
    std::vector<Look> all{kReady, kTalking, kReturn, kStop, kUnlit};
    for (Look look : {looks.running, looks.attention, looks.done, looks.failed}) all.push_back(plain(look));
    return all;
}

}  // namespace

Controller::Controller(StatusBoard &board, KeypadLights &lights, Connect connect)
    : board_(board), lights_(lights), connect_(std::move(connect)) {
    lights_.setConfiguredLooks(each(looks_));
}

void Controller::setLooks(const Looks &looks) {
    looks_ = looks;
    lights_.setConfiguredLooks(each(looks_));
    repaint_ = true;
}

void Controller::preview(Status status, double now) {
    if (suspended_ || now < quietUntil_) return;
    preview_ = status;
    previewUntil_ = now + previewTime(status);
    repaint_ = true;
}

double Controller::previewTime(Status status) const {
    const std::optional<Look> look = looks_.of(status);
    return look && look->sweep ? kSweepPreview : kPreview;
}

double Controller::due() const {
    return sweep_ && sweep_->running ? sweep_->due : std::numeric_limits<double>::infinity();
}

void Controller::suspend() {
    suspended_ = true;
    preview_.reset();
}

void Controller::resume() {
    suspended_ = false;
    repaint_ = true;
}

void Controller::quietUntil(double until) {
    quietUntil_ = until;
    preview_.reset();
    repaint_ = true;
}

void Controller::tick(double now, DialLight dial, DictationCue voice, std::optional<ChatLights> chats) {
    if (resumeAt_ && now >= *resumeAt_) setPaused(false);
    if (suspended_ || now < quietUntil_) return;
    const Status real = board_.display(now);
    if (preview_ && (now >= previewUntil_ || (!paused_ && real == Status::Attention))) {
        preview_.reset();
        repaint_ = true;
    }
    const Status wanted = preview_ ? *preview_ : paused_ ? Status::Idle : real;

    // A preview or sweep takes precedence over the dial. Otherwise it can signal a choice even when the
    // status stays the same, as when a second chat starts working.
    KeypadLights::Overrides overrides{};
    if (chats && !preview_ && wanted != Status::Idle) {
        const auto single = [&](Status status) { return plain(looks_.of(status).value_or(kUnlit)); };
        overrides[static_cast<int>(Control::Left)] = single(chats->a);
        overrides[static_cast<int>(Control::Middle)] = single(chats->b);
        overrides[static_cast<int>(Control::Right)] = kStop;
        overrides[static_cast<int>(Control::Press)] = single(chats->others);
    } else if (auto look = looks_.of(wanted); look && !look->sweep && !preview_ && dial != DialLight::Normal) {
        const auto mode = dial == DialLight::Pulse ? kPulseMode : kStaticMode;
        if (mode != look->mode) {
            look->mode = mode;
            overrides[static_cast<int>(Control::Press)] = look;
        }
    }
    if (!preview_ && !paused_ && voice.key >= 0 && voice.key < kLeds && voice.state != Voice::Off)
        overrides[voice.key] = voice.state == Voice::Return ? kReturn : voice.state == Voice::Active ? kTalking : kReady;
    if (!repaint_ && wanted == requested_ && overrides == overrides_) {
        if (sweep_ && sweep_->running) {
            if (now >= sweep_->due) advance(now);
            return;
        }
        // Recheck for a replugged keypad, and keep trying while a restore is owed.
        if (now - checked_ < kRecheck) return;
        checked_ = now;  // painted() reads files and may stay true, so it too is asked only this often
        try {
            if (wanted == Status::Idle && overrides == KeypadLights::Overrides{} && !lights_.painted()) {
                problem_.reset();  // there is nothing left to do, so nothing left to say
                return;
            }
        } catch (const std::exception &e) {
            problem_ = e.what();
            return;
        }
        // A sweep going one way runs by itself once started: it starts again only if a light has lost it.
        if (sweep_) {
            bool held = false;
            if (reach([&](LedPort &port) { held = lights_.holds(port, sweep_->look); }) && held) return;
        }
    }
    repaint_ = false;
    requested_ = wanted;
    overrides_ = overrides;
    checked_ = now;
    show(wanted, now);
}

void Controller::show(Status status, double now) {
    const std::optional<Look> look = looks_.of(status);
    sweep_.reset();
    if (!look || !look->sweep || overrides_ != KeypadLights::Overrides{}) {
        apply(status);
        return;
    }
    sweep_ = Sweep{*look};
    advance(now);
}

// One turn of the sweep: first every light dark, then a light at a time.
void Controller::advance(double now) {
    Sweep &sweep = *sweep_;
    const bool back = sweep.look.sweep == kSweepBack;
    const bool done = reach([&](LedPort &port) {
        // Also after a connection that had gone stale, which takes the readiness with it.
        if (sweep.turn < 0 || !lights_.prepared()) lights_.prepare(port, {sweep.look, kUnlit});
        if (sweep.turn < 0) {
            for (int led : kLeftToRight) lights_.step(port, led, kUnlit);
        } else if (back) {
            const int led = kThereAndBack[sweep.turn % kPathLength];
            lights_.step(port, led, sweep.look);
            // Its pulse lasts about a second, so a light is put out two turns later, before it would repeat.
            const int last = kThereAndBack[(sweep.turn + kPathLength - 2) % kPathLength];
            if (sweep.turn >= 2 && last != led) lights_.step(port, last, kUnlit);
        } else {
            lights_.step(port, kLeftToRight[sweep.turn], sweep.look);
        }
    });
    if (!done) {
        sweep_.reset();  // tried again from the start at the next recheck
        return;
    }
    const bool first = sweep.turn < 0;
    sweep.turn++;
    if (back && sweep.turn >= 2 + kPathLength) sweep.turn -= kPathLength;  // never back to the first two turns
    if (!back && sweep.turn == kLeds) sweep.running = false;
    // Counted from this write, not from a timetable: a late light then keeps its distance from the next.
    sweep.due = first ? now : now + (back ? kSweepBackGap : kSweepGap);
}

bool Controller::restore() {
    preview_.reset();
    sweep_.reset();
    requested_.reset();  // repaint on the next tick, if there is one
    overrides_ = {};
    return apply(Status::Idle);
}

bool Controller::apply(Status status) {
    const std::optional<Look> look = looks_.of(status);
    try {
        if (!look && overrides_ == KeypadLights::Overrides{} && !lights_.painted()) {
            problem_.reset();
            return true;
        }
    } catch (const std::exception &e) {
        port_.reset();
        problem_ = e.what();
        return false;
    }
    // A sweep would overwrite the dictation light. Keep the other lights in their status colour meanwhile.
    return reach([&](LedPort &port) {
        lights_.apply(port, look ? std::optional(plain(*look)) : std::nullopt, overrides_);
    });
}

template <class Work> bool Controller::reach(Work &&work) {
    try {
        int attempts = port_ ? 2 : 1;  // an open connection may just be stale
        for (;;) {
            try {
                if (!port_) port_ = connect_();
                work(*port_);
                problem_.reset();
                return true;
            } catch (const PortError &) {
                port_.reset();
                if (--attempts == 0) throw;
            }
        }
    } catch (const std::exception &e) {
        port_.reset();
        problem_ = e.what();
        return false;
    }
}

}  // namespace tl
