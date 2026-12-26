#include "app/hands.h"

#include <objbase.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <mutex>
#include <vector>

namespace tl {
namespace {

constexpr const wchar_t *kClass = L"Tapalight.Keys";
constexpr UINT kUpdate = WM_APP, kRelease = WM_APP + 1, kEnd = WM_APP + 2;
constexpr UINT_PTR kPoll = 1;
constexpr UINT kPollEvery = 15;   // milliseconds, while something is held
constexpr UINT kOwedEvery = 250;  // and while a release is still to be delivered, or the list is open
constexpr UINT kPatience = 1000;
constexpr double kSameAgain = 10;  // seconds until the user is told the same thing again
constexpr double kLinger = 1;  // seconds for which the dial stays with us once the list went by itself, or its press
                               // has opened a chat
constexpr int kModifiers = 16;  // a hotkey's identifier is its key, plus kKeys for each combination of them

double seconds() { return static_cast<double>(GetTickCount64()) / 1000.0; }

// How long the message being handled lay in the queue, in seconds. One that another thread sent never lay there.
double waitedInQueue() {
    if (InSendMessage()) return 0;
    const LONG waited = static_cast<LONG>(GetTickCount() - static_cast<DWORD>(GetMessageTime()));
    return waited > 0 ? waited / 1000.0 : 0;  // its clock may be a tick ahead of ours
}

// The control that a hotkey's identifier is of, or -1 if it is none of ours.
int keyOf(WPARAM hotkey) {
    return hotkey < static_cast<WPARAM>(kKeys * kModifiers) ? static_cast<int>(hotkey % kKeys) : -1;
}

}  // namespace

void Bindings::set(const Keys &keys, unsigned taken) {
    // The dial is lent another key when the list opens, and gets its own back when that closes: neither ends anything.
    if (keys != keys_) releaseAll();
    else if (held_ && !(taken & 1u << held_->key)) letGo();
    if (keys != keys_ || taken != taken_) memory_.problem.reset();  // it may be about what has just been changed
    keys_ = keys;
    taken_ = taken;
    for (int key = 0; key < kKeys; key++) {
        const unsigned bit = 1u << key;
        if (!(taken & bit) || actionOf(keys, key).id == "own") {
            if (grabbed_ & bit) grabber_.letGo(key);
            grabbed_ &= ~bit;
            refused_ &= ~bit;
        } else if (!(grabbed_ & bit)) {
            const bool ours = grabber_.grab(key);
            grabbed_ = ours ? grabbed_ | bit : grabbed_;
            refused_ = ours ? refused_ & ~bit : refused_ | bit;
        }
    }
}

void Bindings::pressed(int key, double now, double waited) {
    // One we do not have was on its way when it was let go, or is no press at all.
    if (key < 0 || key >= kKeys || !(grabbed_ & 1u << key)) return;
    if (seen_) return seen_(key);
    if (held_ && held_->key == key && grabber_.held(key)) return;  // the keyboard's repeat
    memory_.problem.reset();
    memory_.notice.reset();
    if (choosing() && usesList(key, now)) return tellWhy(memory_, now);
    const Action &action = actionOf(keys_, key);
    if (linger_ && action.id != "ai-choose") {
        const bool turn = key == static_cast<int>(Control::TurnLeft) || key == static_cast<int>(Control::TurnRight);
        const bool still = !linger_->since || now - waited - *linger_->since < kLinger;  // when it was made
        if (still && !action.atOnce && (turn ? linger_->turns : key == static_cast<int>(Control::Press))) {
            if (turn) linger_->since = now;  // a press is likely to follow
            memory_.notice = turn ? "The list had just closed, so that turn did nothing." : linger_->why;
            return tellWhy(memory_, now);
        }
        if (!still) hide();  // tick() is late
    }
    if (action.id != "none") {  // or Esc, say, would be Ctrl+Esc while Ctrl is held to dictate
        letGo();
        world_.letGoOfLent();
    }
    if (action.release) held_ = {key, &action, bindingOf(keys_, key), keys_.dictation};
    tellHeld();
    action.press({world_, bindingOf(keys_, key), keys_.dictation, key == static_cast<int>(Control::TurnRight), now,
                  memory_, waited});
    if (action.release && !memory_.dictating.active()) held_.reset();  // it could not begin
    tellHeld();
    if (choosing()) {
        showList(now);
        if (actionOf(keys_, static_cast<int>(Control::TurnRight)).id == "own")
            memory_.notice = "To move in this list, give the dial's turn an action in Tapalight's settings.";
    } else if (action.id == "ai-choose" && memory_.notice) {  // the dial may be pressed before that is read
        linger_ = {now, false, *memory_.notice};
    }
    tellWhy(memory_, now);
}

// What a key does to the open list. False if the list is closed and the key is to do its own action.
bool Bindings::usesList(int key, double now) {
    if (key == static_cast<int>(Control::TurnLeft) || key == static_cast<int>(Control::TurnRight)) {
        memory_.picker.turn(key == static_cast<int>(Control::TurnRight), now);
        showList(now);
        return true;
    }
    const Action &action = actionOf(keys_, key);
    const bool dial = key == static_cast<int>(Control::Press) && action.id != "ai-choose" && !action.atOnce;
    // Before anything is opened, as a Stop may come meanwhile. A second press of the dial would do its own action, also
    // one that is made while the chat is being opened, however long that takes.
    const auto chosen = dial ? closeForNow(std::nullopt, false) : closeList();
    if (!dial && action.id != "ai-choose") return false;
    world_.letGoOfLent();
    goTo({world_, bindingOf(keys_, key), keys_.dictation, false, now, memory_}, *chosen);
    return true;
}

void Bindings::showList(double now) {
    shown_ = true;  // first, as whatever fails is then put right by tick()
    linger_.reset();
    world_.showPicker(memory_.picker.view(now));
}

// The list goes, but the dial stays with us for a moment: a press of it may be on its way that is meant for the list, or
// the one that chose may come twice, and that would be Enter, say, if the keypad had its key back.
std::optional<SessionInfo> Bindings::closeForNow(std::optional<double> since, bool turns) {
    auto chosen = memory_.picker.close();
    linger_ = {since, turns, "The list had just closed, so that press did nothing."};
    world_.showPicker(PickerView{});
    return chosen;
}

// Throws nothing, or a Stop would be lost with it: tick() tries again.
void Bindings::hide() {
    linger_.reset();
    if (!shown_) return;
    try {
        world_.showPicker(std::nullopt);
        shown_ = false;
    } catch (const std::exception &) {
        // out of memory
    }
}

std::optional<SessionInfo> Bindings::closeList() {
    auto chosen = memory_.picker.close();
    hide();
    return chosen;
}

void Bindings::pressedMeanwhile(int key, double now) {
    if (key < 0 || key >= kKeys || !(grabbed_ & 1u << key)) return;
    const Action &action = actionOf(keys_, key);
    if (!action.atOnce) return;
    try {
        world_.letGoOfLent();  // one pressed since the other action began: Esc would be Ctrl+Esc
        Memory apart;          // what is held, and what the other action has to say, stay as they are
        action.press({world_, bindingOf(keys_, key), keys_.dictation, key == static_cast<int>(Control::TurnRight),
                      now, apart});
        tellWhy(apart, now);
    } catch (const std::exception &) {
        // out of memory: this one is lost, and nothing may be thrown through the shell, whose loop this runs in
    }
}

// The dial may turn many times a second, and a key that does nothing is soon pressed again.
void Bindings::tellWhy(const Memory &memory, double now) {
    const auto &why = memory.notice ? memory.notice : memory.problem;
    if (!why) return;
    if (const auto last = said_.find(*why); last != said_.end() && now - last->second < kSameAgain) return;
    said_[*why] = now;
    world_.tell(*why);
}

void Bindings::tick(double now) {
    // The release first, or dictation could begin just after the key was let go.
    if (held_ && !grabber_.held(held_->key)) letGo();
    if (memory_.dictating.active() || memory_.dictating.owes()) memory_.dictating.tick(world_, now);
    if (!memory_.dictating.active()) held_.reset();
    tellHeld();
    if (!shown_) return;
    if (choosing()) {
        if (!memory_.picker.expired(now)) memory_.picker.refresh(world_.sessions());
        if (choosing() && !memory_.picker.expired(now)) showList(now);
        else closeForNow(now, true);
    } else if (linger_ && !linger_->since) {
        linger_->since = now;
    } else if (!linger_ || now - *linger_->since >= kLinger) {
        hide();
    }
}

void Bindings::releaseAll() {
    closeList();
    letGo();
}

void Bindings::letGo() {
    if (!held_) return;
    const Held held = *std::exchange(held_, std::nullopt);
    held.action->release({world_, held.binding, held.dictation, false, 0, memory_});
    tellHeld();
}

std::optional<std::string> Bindings::problem() const {
    if (!refused_) return memory_.problem;
    std::string which;
    for (int key = 0; key < kKeys; key++)
        if (refused_ & 1u << key)
            which += (which.empty() ? "F" : ", F") + std::to_string(19 + key) + " (" + kControlNames[key] + ")";
    return "Another program is using what Tapalight needs: " + which + ".";
}

void Bindings::setObserver(std::function<void(int)> seen) {
    if (seen) releaseAll();
    seen_ = std::move(seen);
}

void Bindings::tellHeld() {
    const int key = held_ ? held_->key : -1;
    if (std::exchange(told_, key) != key) world_.holding(key);
}

struct Hands::State {
    // That thread's alone.
    std::shared_ptr<World> world;
    std::function<std::unique_ptr<Grabber>(HWND)> makeGrabber;
    std::unique_ptr<Grabber> grabber;
    std::optional<Bindings> bindings;
    bool working = false;
    UINT polling = 0;  // how often, or 0
    std::vector<UINT> later;

    std::promise<void> ready, ended;
    std::atomic<HWND> window = nullptr;

    // Shared, under the mutex.
    std::mutex mutex;
    Keys keys;
    unsigned taken = 0;
    std::function<void(int)> seen;
    bool seenChanged = false;
    std::optional<std::string> problem;

    void one(HWND at, UINT message, WPARAM wParam) {
        if (!window) return;  // it has ended
        switch (message) {
            case WM_HOTKEY:
                bindings->pressed(keyOf(wParam), seconds(), waitedInQueue());
                break;
            case WM_TIMER:
                bindings->tick(seconds());
                break;
            case kRelease:
                bindings->releaseAll();
                break;
            case kUpdate: {
                std::unique_lock lock(mutex);
                const Keys chosen = keys;
                const unsigned bits = taken;
                const bool observe = std::exchange(seenChanged, false);
                std::function<void(int)> observer = seen;
                lock.unlock();
                if (observe) bindings->setObserver(std::move(observer));
                bindings->set(chosen, bits);
                break;
            }
            case kEnd:
                bindings->releaseAll();
                bindings->set({}, 0);
                // Nobody is left to try later, so for a moment here. The one who waits gives up after kPatience.
                for (int tries = 0; tries < 10 && bindings->mayBeDown(); tries++) {
                    Sleep(50);
                    bindings->tick(seconds());
                }
                window = nullptr;
                DestroyWindow(at);
                PostQuitMessage(0);
                return;
        }
    }

    // One thing at a time: the shell may run a message loop of its own while it opens something. A key that is
    // pressed meanwhile is done at once if its action may be and ignored if not, and the rest waits.
    void handle(HWND at, UINT message, WPARAM wParam) {
        if (working) {
            if (message == WM_HOTKEY) {
                if (window) bindings->pressedMeanwhile(keyOf(wParam), seconds());
            } else if (message != WM_TIMER && std::ranges::find(later, message) == later.end()) {
                later.push_back(message);
            }
            return;
        }
        working = true;
        const auto attempt = [&](UINT what, WPARAM with) {
            try {
                one(at, what, with);
            } catch (const std::exception &) {
                // out of memory: this one is lost, but what is held must still be let go
            }
        };
        attempt(message, wParam);
        while (!later.empty()) {
            const UINT next = later.front();
            later.erase(later.begin());
            attempt(next, 0);
        }
        working = false;
        if (!window) return;
        const UINT every = bindings->busy() ? kPollEvery : bindings->owing() || bindings->showing() ? kOwedEvery : 0;
        if (every != polling) {
            polling = every;
            if (polling) SetTimer(at, kPoll, polling, nullptr);
            else KillTimer(at, kPoll);
        }
        const std::lock_guard lock(mutex);
        problem = bindings->problem();
    }
};

LRESULT CALLBACK Hands::proc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    auto *state = reinterpret_cast<State *>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (!state || (message != WM_HOTKEY && message != WM_TIMER && (message < kUpdate || message > kEnd)))
        return DefWindowProcW(window, message, wParam, lParam);
    try {
        state->handle(window, message, wParam);
    } catch (const std::exception &) {
        // out of memory for the text of a problem
    }
    return 0;
}

void Hands::run(const std::shared_ptr<State> &state) {
    const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);  // the shell opens things through it
    WNDCLASSW kind{};
    kind.lpfnWndProc = proc;
    kind.hInstance = GetModuleHandleW(nullptr);
    kind.lpszClassName = kClass;
    RegisterClassW(&kind);
    const HWND window =
        CreateWindowExW(0, kClass, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, kind.hInstance, nullptr);
    if (window) {
        state->grabber = state->makeGrabber(window);
        state->later.reserve(3);  // one of each at most, so that putting one off cannot fail
        state->bindings.emplace(*state->world, *state->grabber);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(state.get()));
        state->window = window;
    } else {
        const std::lock_guard lock(state->mutex);
        state->problem = "Windows did not let Tapalight listen for the keypad's keys.";
    }
    state->ready.set_value();
    MSG message;
    while (window && GetMessageW(&message, nullptr, 0, 0) > 0) DispatchMessageW(&message);
    state->bindings.reset();
    state->grabber.reset();
    state->world.reset();
    if (SUCCEEDED(com)) CoUninitialize();
    state->ended.set_value();
}

Hands::Hands(std::shared_ptr<World> world, std::function<std::unique_ptr<Grabber>(HWND)> makeGrabber)
    : state_(std::make_shared<State>()) {
    state_->world = std::move(world);
    state_->makeGrabber = std::move(makeGrabber);
    ended_ = state_->ended.get_future();
    auto ready = state_->ready.get_future();
    thread_ = std::thread([state = state_] { run(state); });
    ready.wait();
}

void Hands::set(const Keys &keys, unsigned taken) {
    {
        const std::lock_guard lock(state_->mutex);
        // With a problem it is worth another try: the other program may have ended.
        if (keys == state_->keys && taken == state_->taken && !state_->problem) return;
        state_->keys = keys;
        state_->taken = taken;
    }
    if (const HWND window = state_->window) PostMessageW(window, kUpdate, 0, 0);
}

void Hands::releaseAll() {
    DWORD_PTR ignored = 0;
    if (const HWND window = state_->window)
        SendMessageTimeoutW(window, kRelease, 0, 0, SMTO_NORMAL, kPatience, &ignored);
}

void Hands::stop() {
    if (!thread_.joinable()) return;
    if (const HWND window = state_->window) PostMessageW(window, kEnd, 0, 0);
    if (ended_.wait_for(std::chrono::milliseconds(kPatience)) == std::future_status::ready) thread_.join();
    else thread_.detach();
}

std::optional<std::string> Hands::problem() {
    const std::lock_guard lock(state_->mutex);
    return state_->problem;
}

void Hands::setObserver(std::function<void(int)> seen) {
    {
        const std::lock_guard lock(state_->mutex);
        state_->seen = std::move(seen);
        state_->seenChanged = true;
    }
    if (const HWND window = state_->window) PostMessageW(window, kUpdate, 0, 0);
}

}  // namespace tl
