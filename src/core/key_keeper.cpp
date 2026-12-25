#include "core/key_keeper.h"

#include <algorithm>
#include <chrono>
#include <exception>
#include <thread>
#include <utility>

namespace tl {

namespace {

constexpr double kLongestWait = 2;  // seconds for a lent key to come up

// Under 200 characters, which is what Windows asks of a message beside the clock.
constexpr const char *kLeftLent =
    "Your keypad's keys were still set for Tapalight from an earlier run. Without Tapalight running, such a key "
    "does nothing by itself. They are right again now.";

}  // namespace

KeyKeeper::KeyKeeper(std::filesystem::path folder, Connect connect, std::shared_ptr<Keyboard> keyboard)
    : keys_(std::move(folder)), connect_(std::move(connect)), keyboard_(std::move(keyboard)) {}

bool KeyKeeper::shouldWait(const KeyWishes &wishes, double now) {
    bool down = false;
    for (int key = 0; key < kKeys; key++) {
        const auto &lent = keys_.lent(key);
        const KeyWish &next = wishes[key], &last = wishes_[key];
        const bool same = !next.keys.empty() && !last.keys.empty() && next.now == last.now &&
                          next.shown == last.shown;
        down = down || (lent && !same && keyboard_->down(*lent));
    }
    if (!down) waitingSince_.reset();
    else if (!waitingSince_) waitingSince_ = now;
    return down && now - *waitingSince_ < kLongestWait;
}

void KeyKeeper::letGo(const KeypadKey &key) {
    if (!keyboard_->letGo(key) && std::ranges::find(owed_, key) == owed_.end()) owed_.push_back(key);
}

void KeyKeeper::letGoOfAll() {
    for (int key = 0; key < kKeys; key++)
        if (keys_.lent(key)) letGo(*keys_.lent(key));
}

void KeyKeeper::letGoOwed() {
    std::erase_if(owed_, [&](const KeypadKey &key) { return keyboard_->letGo(key); });
}

void KeyKeeper::finish() {
    if (failed_) letGoOfAll();
    for (int tries = 0; tries < 10 && !owed_.empty(); tries++) {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        letGoOwed();
    }
}

// Lets go of what it takes away, even if it then fails: the next try knows nothing of it.
unsigned KeyKeeper::apply(const KeyWishes &wishes, bool everything) {
    std::array<std::optional<KeypadKey>, kKeys> before;
    for (int key = 0; key < kKeys; key++) before[key] = keys_.lent(key);
    const auto settle = [&] {
        const std::vector<KeypadKey> &replaced = keys_.replaced();
        for (const KeypadKey &key : replaced)
            // One that another control still has may well be held there.
            if (std::ranges::count(before, key) <= std::ranges::count(replaced, key)) letGo(key);
        for (int key = 0; key < kKeys; key++)
            if (keys_.lent(key) && keys_.lent(key) != before[key]) keyboard_->given(*keys_.lent(key));
    };
    try {
        const unsigned taken = keys_.apply(*port_, wishes, everything);
        settle();
        return taken;
    } catch (const std::exception &) {
        settle();
        throw;
    }
}

bool KeyKeeper::keep(const KeyWishes &wishes, bool everything) {
    const bool any = anyWish(wishes);
    const bool needed = any || keys_.owed();
    taken_ = 0;
    wishes_ = wishes;
    waitingSince_.reset();
    try {
        if (needed) {
            for (int attempts = port_ ? 2 : 1;;) {  // an open connection may just be stale
                try {
                    if (!port_) {
                        port_ = connect_();
                        everything = true;  // it may have been unplugged meanwhile
                    }
                    taken_ = apply(wishes, everything);
                    break;
                } catch (const PortError &) {
                    port_.reset();
                    if (--attempts == 0) throw;
                }
            }
        }
        failed_ = false;
        if (!any) port_.reset();
        problem_ = needed ? keys_.notice() : std::nullopt;
        if (!problem_ && !news_ && keys_.foundLeft()) news_ = kLeftLent;
        return true;
    } catch (const std::exception &e) {
        port_.reset();
        problem_ = e.what();
        failed_ = true;
        if (dynamic_cast<const Absent *>(&e)) {
            letGoOfAll();
            keys_.forgetLent();  // once: it may be on another keyboard from now on
        }
        return false;
    }
}

}  // namespace tl
