#include "app/hands.h"

#include <objbase.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <mutex>
#include <vector>

#include "core/chat_slots.h"

namespace tl {
namespace {

constexpr const wchar_t *kClass = L"Tapalight.Keys";
constexpr UINT kUpdate = WM_APP, kRelease = WM_APP + 1, kVisit = WM_APP + 2, kEnd = WM_APP + 3;
constexpr UINT_PTR kPoll = 1;
constexpr UINT kPollEvery = 15;   // milliseconds, while something is held
constexpr UINT kOwedEvery = 250;  // and while a release is still to be delivered, or the list is open
constexpr UINT kPatience = 1000;
constexpr double kSameAgain = 10;  // seconds until the user is told the same thing again
constexpr double kLinger = 1;  // seconds for which the dial stays with us once the list went by itself, or its press
                               // has opened a chat
constexpr int kModifiers = 16;  // a hotkey's identifier is its key, plus kKeys for each combination of them
constexpr double kManageAfter = 0.55;
constexpr int kDial = static_cast<int>(Control::Press);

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

bool chooses(const Action &action) {
    return action.id == "ai-choose" || action.id == "ai-review" || action.id == "ai-review-waiting";
}

bool stillOffered(const PickerOption &choice, const SessionInfo &chat) {
    if (choice.command == PickerCommand::Clear) return choice.completion == chat.completion;
    if (choice.command == PickerCommand::Unpin) return chat.pinned && chat.slot == choice.slot;
    if (choice.command != PickerCommand::Remind) return true;
    const auto &requests = choice.reminder == Reminder::Restore ? chat.muted : chat.requests;
    return std::ranges::find(requests, choice.request) != requests.end();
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
    if (key == kDial && dialDown_) return;
    if (held_ && held_->key == key && grabber_.held(key)) return;  // the keyboard's repeat
    memory_.problem.reset();
    memory_.notice.reset();
    if (choosing() && usesList(key, now)) return tellWhy(memory_, now);
    const Action &action = actionOf(keys_, key);
    // A wait can disappear between two presses, leaving a different chat as the only direct link.
    const bool reviewWaits = action.id == "ai-review-waiting";
    if (linger_ && (!chooses(action) || (reviewWaits && linger_->turns))) {
        const bool turn = key == static_cast<int>(Control::TurnLeft) || key == static_cast<int>(Control::TurnRight);
        const bool still = !linger_->since || now - waited - *linger_->since < kLinger;  // when it was made
        if (still && !action.atOnce && (turn ? linger_->turns : reviewWaits || key == static_cast<int>(Control::Press))) {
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
    if (action.release) {
        held_ = {key, &action, bindingOf(keys_, key), keys_.dictation};
        dictationKey_ = key;
    }
    tellHeld();
    action.press({world_, bindingOf(keys_, key), keys_.dictation, key == static_cast<int>(Control::TurnRight), now,
                  memory_, waited, clock_});
    if (action.release && !memory_.dictating.active()) held_.reset();  // it could not begin
    tellHeld();
    if (choosing()) {
        showList(now);
        if (actionOf(keys_, static_cast<int>(Control::TurnRight)).id == "own")
            memory_.notice = "To move in this list, give the dial's turn an action in Tapalight's settings.";
    } else if (chooses(action) && memory_.notice) {  // the dial may be pressed before that is read
        memory_.acceptAfter = now + kLinger;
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
    const bool dial = key == static_cast<int>(Control::Press) && !chooses(action) && !action.atOnce;
    auto &picker = memory_.picker;
    // The list never takes focus. A separate Accept would go to whatever is behind the list.
    if (!dial && action.id == "ai-accept") {
        memory_.notice = picker.hasOptions() ? "Accept pressed nothing. Press the key that opened the list to choose."
                                             : "Accept pressed nothing. Press the key that opened the list to go to the selected chat.";
        return true;
    }
    const bool switching = picker.hasOptions() && picker.option().command == PickerCommand::Layout;
    if (!dial && !chooses(action) && !(switching && action.id == "switch-layout")) {
        closeList();
        memory_.acceptAfter = now + kLinger;
        return false;
    }
    if (key == kDial && !picker.hasOptions() && grabber_.held(key)) {
        dialDown_ = now;  // poll for release without delaying Stop
        return true;
    }
    selectFromList(key, now);
    return true;
}

void Bindings::selectFromList(int key, double now) {
    auto &picker = memory_.picker;
    const auto choice = picker.hasOptions() ? picker.option() : PickerOption{PickerCommand::Open};
    if (choice.command == PickerCommand::Back) {
        picker.back(now);
        return showList(now);
    }
    if (choice.command == PickerCommand::Layout) {
        closeList();
        memory_.acceptAfter = now + kLinger;
        world_.letGoOfLent();
        return world_.switchLayout(choice.layout);
    }
    // Recheck before acting, even if the press landed between two refreshes.
    picker.refresh(world_.sessions());
    const bool changed = picker.linkChanged();
    if (!choosing() || changed || !stillOffered(choice, picker.selected())) {
        memory_.acceptAfter = now + kLinger;
        if (!choosing()) memory_.notice = "That chat is no longer in the list.";
        else if (changed) memory_.notice = "That chat changed. Open the list again to see the current chats.";
        else memory_.notice = "That action changed. Open the list again to see the current choices.";
        closeForNow(now, true);
        return;
    }
    const bool guardDial = key == kDial && !chooses(actionOf(keys_, key));
    const auto chosen = guardDial ? closeForNow(std::nullopt, false) : closeList();
    if (choice.command != PickerCommand::Open) {
        memory_.acceptAfter = now + kLinger;
        return world_.manageChat(*chosen, choice);
    }
    world_.letGoOfLent();
    goTo({world_, bindingOf(keys_, key), keys_.dictation, false, now, memory_, 0, clock_}, *chosen);
}

void Bindings::visit(const SessionInfo &shown, bool waitingOnly, double now) {
    releaseAll();
    memory_.notice.reset();
    memory_.problem.reset();
    // Do not use a position in a newer list, nor a link that now goes to a different chat.
    const auto current = world_.sessions();
    const auto found = std::ranges::find_if(current, [&](const SessionInfo &s) {
        return s.tool == shown.tool && s.session == shown.session;
    });
    if (found == current.end() || (waitingOnly && found->status != Status::Attention) ||
        sessionLink(*found).uri != sessionLink(shown).uri) {
        memory_.notice = "That chat changed. Open the tray menu again to see the current list.";
        memory_.acceptAfter = now + kLinger;
    } else {
        world_.letGoOfLent();
        goTo({world_, keys_.press, keys_.dictation, false, now, memory_, 0, clock_}, *found);
    }
    tellWhy(memory_, now);
}

void Bindings::showList(double now) {
    shown_ = true;  // first, as whatever fails is then put right by tick()
    linger_.reset();
    auto view = memory_.picker.view(now);
    view.canManage = keys_.press.action != "own" && !actionOf(keys_, kDial).atOnce && keys_.turn.action != "own";
    world_.showPicker(view);
}

// The list goes, but the dial stays with us for a moment: a press of it may be on its way that is meant for the list, or
// the one that chose may come twice, and that would be Enter, say, if the keypad had its key back.
std::optional<SessionInfo> Bindings::closeForNow(std::optional<double> since, bool turns) {
    dialDown_.reset();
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
    dialDown_.reset();
    auto chosen = memory_.picker.close();
    hide();
    return chosen;
}

void Bindings::pressedMeanwhile(int key, double now) {
    if (key < 0 || key >= kKeys || !(grabbed_ & 1u << key)) return;
    const Action &action = actionOf(keys_, key);
    if (!action.atOnce) return;
    if (action.id == "ai-stop") memory_.dictating.cancelPending();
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
    if (dialDown_) {
        const bool held = grabber_.held(kDial);
        auto &picker = memory_.picker;
        if (!held) {
            dialDown_.reset();
            if (!picker.hasOptions()) {
                selectFromList(kDial, now);
                return tellWhy(memory_, now);
            }
        } else if (!picker.hasOptions() && now - *dialDown_ >= kManageAfter) {
            picker.refresh(world_.sessions());
            picker.manage(usesSlot(keys_, ChatSlot::A), usesSlot(keys_, ChatSlot::B), now);
            if (!choosing()) {
                memory_.acceptAfter = now + kLinger;
                closeForNow(now, true);
                return;
            }
        } else if (!picker.expired(now)) return;
    }
    if (choosing()) {
        if (!memory_.picker.expired(now)) memory_.picker.refresh(world_.sessions());
        if (choosing() && !memory_.picker.expired(now)) showList(now);
        else {
            memory_.acceptAfter = now + kLinger;
            closeForNow(now, true);
        }
    } else if (linger_ && !linger_->since) {
        linger_->since = now;
    } else if (!linger_ || now - *linger_->since >= kLinger) {
        hide();
    }
}

void Bindings::releaseAll() {
    // A tray layout change releases the old keys before installing the new ones.
    if (choosing()) memory_.acceptAfter = (clock_ ? clock_() : seconds()) + kLinger;
    closeList();
    letGo();
}

void Bindings::letGo() {
    if (!held_) {
        memory_.dictating.cancelPending();
        return tellHeld();
    }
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
    const Voice voice = memory_.dictating.feedback();
    const DictationCue cue = voice == Voice::Off ? DictationCue{} : DictationCue{dictationKey_, voice};
    if (key == told_ && cue == cue_) return;
    world_.holding(key, cue);
    told_ = key;
    cue_ = cue;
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
    std::optional<std::pair<SessionInfo, bool>> visit;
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
            case kVisit: {
                std::unique_lock lock(mutex);
                const auto request = std::exchange(visit, std::nullopt);
                lock.unlock();
                if (request) bindings->visit(request->first, request->second, seconds());
                break;
            }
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
        const bool pending = bindings->owing() || bindings->ready() || bindings->showing();
        const UINT every = bindings->busy() ? kPollEvery : pending ? kOwedEvery : 0;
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
        state->later.reserve(4);  // one of each at most, so that putting one off cannot fail
        state->bindings.emplace(*state->world, *state->grabber, seconds);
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

void Hands::visit(const SessionInfo &shown, bool waitingOnly) {
    {
        const std::lock_guard lock(state_->mutex);
        state_->visit.emplace(shown, waitingOnly);
    }
    if (const HWND window = state_->window) PostMessageW(window, kVisit, 0, 0);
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
