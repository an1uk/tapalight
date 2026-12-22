// The KB1 on USB. Only the packets of core/packets.h are ever sent to it.
#pragma once
#include <memory>

#include "core/port.h"

namespace tl {

// Opens the one keypad and checks its model and firmware. Throws PortError or Unsupported.
std::unique_ptr<LedPort> openKeypad();

enum class Keypad { Connected, NotFound, MoreThanOne, Untested, Error };

// What openKeypad() would find. Asks the keypad for its device information only; never throws.
Keypad checkKeypad();

}  // namespace tl
