#include "core/controller.h"

#include <exception>

namespace tl {
namespace {

std::vector<Look> each(const Looks &looks) { return {looks.running, looks.attention, looks.done, looks.failed}; }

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
    previewUntil_ = now + kPreview;
    repaint_ = true;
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

void Controller::tick(double now) {
    if (suspended_ || now < quietUntil_) return;
    const Status real = board_.display(now);
    if (preview_ && (now >= previewUntil_ || (!paused_ && real == Status::Attention))) {
        preview_.reset();
        repaint_ = true;
    }
    const Status wanted = preview_ ? *preview_ : paused_ ? Status::Idle : real;

    if (!repaint_ && wanted == requested_) {
        // Recheck for a replugged keypad, and keep trying while a restore is owed.
        if (now - checked_ < kRecheck) return;
        checked_ = now;  // painted() reads files and may stay true, so it too is asked only this often
        try {
            if (wanted == Status::Idle && !lights_.painted()) {
                problem_.reset();  // there is nothing left to do, so nothing left to say
                return;
            }
        } catch (const std::exception &e) {
            problem_ = e.what();
            return;
        }
    }
    repaint_ = false;
    requested_ = wanted;
    checked_ = now;
    apply(wanted);
}

bool Controller::restore() {
    preview_.reset();
    requested_.reset();  // repaint on the next tick, if there is one
    return apply(Status::Idle);
}

bool Controller::apply(Status status) {
    const std::optional<Look> look = looks_.of(status);
    try {
        if (!look && !lights_.painted()) {
            problem_.reset();
            return true;
        }
        int attempts = port_ ? 2 : 1;  // an open connection may just be stale
        for (;;) {
            try {
                if (!port_) port_ = connect_();
                lights_.apply(*port_, look);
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
