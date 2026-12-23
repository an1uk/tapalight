#include "core/key_keeper.h"

#include <algorithm>
#include <exception>
#include <utility>

namespace tl {

namespace {

constexpr double kLongestWait = 2;  // seconds for a lent key to come up

}  // namespace

KeyKeeper::KeyKeeper(std::filesystem::path folder, Connect connect, std::shared_ptr<Keyboard> keyboard)
    : keys_(std::move(folder)), connect_(std::move(connect)), keyboard_(std::move(keyboard)) {}

bool KeyKeeper::shouldWait(const KeyWishes &wishes, double now) {
    bool down = false;
    for (int key = 0; key < kKeys && !failed_; key++) {
        const auto &lent = keys_.lent(key);
        const KeyWish &next = wishes[key], &last = wishes_[key];
        const bool same = !next.keys.empty() && !last.keys.empty() && next.now == last.now;
        down = down || (lent && !same && keyboard_->down(*lent));
    }
    if (!down) waitingSince_.reset();
    else if (!waitingSince_) waitingSince_ = now;
    return down && now - *waitingSince_ < kLongestWait;
}

void KeyKeeper::letGo(const std::vector<KeypadKey> &keys) {
    for (const KeypadKey &key : keys)
        if (keyboard_->down(key)) keyboard_->letGo(key);
}

bool KeyKeeper::keep(const KeyWishes &wishes, bool everything) {
    const bool any = anyWish(wishes);
    const bool needed = any || keys_.owed();
    std::vector<KeypadKey> before;
    for (int key = 0; key < kKeys; key++)
        if (keys_.lent(key)) before.push_back(*keys_.lent(key));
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
                    taken_ = keys_.apply(*port_, wishes, everything);
                    break;
                } catch (const PortError &) {
                    port_.reset();
                    if (--attempts == 0) throw;
                }
            }
            const std::vector<KeypadKey> &replaced = keys_.replaced();
            std::vector<KeypadKey> gone = replaced;
            // One that another control still has may well be held there.
            std::erase_if(gone, [&](const KeypadKey &key) {
                return std::ranges::count(before, key) > std::ranges::count(replaced, key);
            });
            if (!failed_) letGo(gone);
        }
        failed_ = false;
        if (!any) port_.reset();
        problem_ = needed ? keys_.notice() : std::nullopt;
        return true;
    } catch (const std::exception &e) {
        port_.reset();
        problem_ = e.what();
        if (!std::exchange(failed_, true)) letGo(before);  // once: it may be on another keyboard from now on
        return false;
    }
}

}  // namespace tl
