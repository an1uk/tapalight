#include "core/key_keeper.h"

#include <algorithm>
#include <exception>

namespace tl {

KeyKeeper::KeyKeeper(std::filesystem::path folder, Connect connect)
    : keys_(std::move(folder)), connect_(std::move(connect)) {}

bool KeyKeeper::keep(const KeyWishes &wishes) {
    const bool any = std::ranges::any_of(wishes, &KeyWish::take);
    const bool needed = any || keys_.owed();
    taken_ = 0;
    try {
        if (needed) {
            for (int attempts = port_ ? 2 : 1;;) {  // an open connection may just be stale
                try {
                    if (!port_) port_ = connect_();
                    taken_ = keys_.apply(*port_, wishes);
                    break;
                } catch (const PortError &) {
                    port_.reset();
                    if (--attempts == 0) throw;
                }
            }
        }
        if (!any) port_.reset();
        problem_ = needed ? keys_.notice() : std::nullopt;
        return true;
    } catch (const std::exception &e) {
        port_.reset();
        problem_ = e.what();
        return false;
    }
}

}  // namespace tl
