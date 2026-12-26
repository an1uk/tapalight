// Keeps the keypad showing the board's status, reconnecting as needed, and shows previews of a look. A look that
// sweeps is written one light at a time, at the times due() gives: tick() never waits.
// Not thread safe: one thread owns it, the board and the keypad. Times are in seconds, from a clock
// that never goes back.
#pragma once
#include <functional>
#include <memory>
#include <optional>
#include <string>

#include "core/chat_slots.h"
#include "core/lighting.h"

namespace tl {

// Opens the keypad. Throws PortError or Unsupported.
using Connect = std::function<std::unique_ptr<LedPort>()>;

enum class DialLight { Normal, Solid, Pulse };

class Controller {
public:
    static constexpr double kRecheck = 10, kPreview = 3, kSweepPreview = 8;
    // Seconds between the lights of a sweep: going one way, and there and back. Both were tried on a KB1.
    static constexpr double kSweepGap = 0.44, kSweepBackGap = 0.7;

    Controller(StatusBoard &board, KeypadLights &lights, Connect connect);

    // Repaints on the next tick.
    void setLooks(const Looks &looks);
    void setPaused(bool paused) {
        paused_ = paused;
        resumeAt_.reset();
    }
    void pauseUntil(double until) {
        paused_ = true;
        resumeAt_ = until;
    }
    std::optional<double> resumeAt() const { return resumeAt_; }
    // Shows that status's look from the next tick, for kPreview seconds, paused or not. Ignored while
    // suspended or quiet, and, unless paused, cancelled by a real "needs you".
    void preview(Status status, double now);
    // For how long a preview of that status shows: a sweep needs longer to be seen.
    double previewTime(Status status) const;
    // When tick() next has a light of a sweep to write, or infinity.
    double due() const;
    // Between these nothing is painted by tick(). restore() still works: call it to restore first.
    void suspend();
    void resume();
    // As suspend(), ending by itself at that time.
    void quietUntil(double until);
    void tick(double now, DialLight dial = DialLight::Normal, DictationCue voice = {},
              std::optional<ChatLights> chats = {});
    // Puts the user's own lighting back now. False if a status colour may still be showing.
    bool restore();
    // What the keypad was last asked to show, a preview included.
    Status shown() const { return requested_.value_or(Status::Idle); }
    bool paused() const { return paused_; }
    std::optional<std::string> problem() const { return problem_; }

private:
    // A sweep under way, or one going one way whose lights have all been started.
    struct Sweep {
        Look look;
        int turn = -1;  // -1: the lights are yet to be made dark
        double due = 0;
        bool running = true;
    };

    bool apply(Status status);
    void show(Status status, double now);
    void advance(double now);
    // Does that with the keypad, connecting first if need be. False, and a problem, if it could not be done.
    template <class Work> bool reach(Work &&work);

    StatusBoard &board_;
    KeypadLights &lights_;
    Connect connect_;
    std::unique_ptr<LedPort> port_;
    Looks looks_;
    std::optional<Status> requested_, preview_;
    KeypadLights::Overrides overrides_{};
    std::optional<double> resumeAt_;
    std::optional<Sweep> sweep_;
    std::optional<std::string> problem_;
    double checked_ = 0, previewUntil_ = 0, quietUntil_ = 0;
    bool paused_ = false, suspended_ = false, repaint_ = false;
};

}  // namespace tl
