// What the actions reach: the real PC, or for --simulate a file that says what would have been done. This and
// hotkeys() are all that sends keys, opens things or takes hotkeys, and the tests are built without it.
#pragma once
#include <filesystem>
#include <memory>

#include "app/engine.h"
#include "app/hands.h"

namespace tl {

// The engine is not kept alive: once it is gone, there are no sessions and nothing to pause.
std::shared_ptr<World> realWorld(std::weak_ptr<Engine> engine);
// Adds a line to actions.txt in that folder for each call. The app in front is the one front.txt there names:
// claude, codex or terminal.
std::shared_ptr<World> simulatedWorld(std::weak_ptr<Engine> engine, std::filesystem::path folder);

// F19 to F24 as hotkeys that report to that window.
std::unique_ptr<Grabber> hotkeys(HWND window);
// Takes nothing. A key is held while there is a held.txt in that folder.
std::function<std::unique_ptr<Grabber>(HWND)> simulatedGrabber(std::filesystem::path folder);

}  // namespace tl
