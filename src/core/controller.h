// Keeps the keypad showing the board's status, reconnecting as needed, and shows previews of a look.
// Not thread safe: one thread owns it, the board and the keypad. Times are in seconds, from a clock
// that never goes back.
#pragma once
#include <functional>
#include <memory>
#include <optional>
#include <string>

#include "core/lighting.h"

namespace tl {

// Opens the keypad. Throws PortError or Unsupported.
using Connect = std::function<std::unique_ptr<LedPort>()>;

class Controller {
public:
    static constexpr double kRecheck = 10, kPreview = 3;

    Controller(StatusBoard &board, KeypadLights &lights, Connect connect);

    // Repaints on the next tick.
    void setLooks(const Looks &looks);
    void setPaused(bool paused) { paused_ = paused; }
    // Shows that status's look from the next tick, for kPreview seconds, paused or not. Ignored while
    // suspended or quiet, and, unless paused, cancelled by a real "needs you".
    void preview(Status status, double now);
    // Between these nothing is painted by tick(). restore() still works: call it to restore first.
    void suspend();
    void resume();
    // As suspend(), ending by itself at that time.
    void quietUntil(double until);
    void tick(double now);
    // Puts the user's own lighting back now. False if a status colour may still be showing.
    bool restore();
    // What the keypad was last asked to show, a preview included.
    Status shown() const { return requested_.value_or(Status::Idle); }
    bool paused() const { return paused_; }
    std::optional<std::string> problem() const { return problem_; }

private:
    bool apply(Status status);

    StatusBoard &board_;
    KeypadLights &lights_;
    Connect connect_;
    std::unique_ptr<LedPort> port_;
    Looks looks_;
    std::optional<Status> requested_, preview_;
    std::optional<std::string> problem_;
    double checked_ = 0, previewUntil_ = 0, quietUntil_ = 0;
    bool paused_ = false, suspended_ = false, repaint_ = false;
};

}  // namespace tl
