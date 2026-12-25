// What the actions reach: the real PC, or for --simulate a file that says what would have been done. This and
// hotkeys() are all that sends keys, opens things or takes hotkeys, and the tests are built without it.
#pragma once
#include <filesystem>
#include <functional>
#include <memory>

#include "app/engine.h"
#include "app/hands.h"

namespace tl {

// What is in front, the keyboard layouts and which keys are down.
std::shared_ptr<Desk> realDesk();
// The same as files in that folder say: front.txt as below, a layout.txt that says "french" if the layout is, and in
// down.txt the keys shown as down, as in keys.json. One that is let go of is a line in actions.txt.
std::shared_ptr<Desk> simulatedDesk(std::filesystem::path folder);
// Calls changed() whenever another app may have come to the front, until what it returns is gone. The thread that asks
// has to have a message loop, and hears it there.
std::shared_ptr<void> watchFront(std::function<void()> changed);
// The same whenever a file in that folder changes, on some other thread.
std::shared_ptr<void> watchSimulatedFront(const std::filesystem::path &folder, std::function<void()> changed);

// The engine is not kept alive: once it is gone, there are no sessions and nothing to pause.
// tell shows the user a short message, and pick the list of chats, as World::showPicker(); both are called on the
// thread that does the actions, and must not wait.
using Pick = std::function<void(const std::optional<PickerView> &)>;
std::shared_ptr<World> realWorld(std::weak_ptr<Engine> engine, std::function<void(const std::string &)> tell,
                                 Pick pick);
// Adds a line to actions.txt in that folder for each call. The app in front is the one front.txt there names:
// a tool's id, terminal or editor.
std::shared_ptr<World> simulatedWorld(std::weak_ptr<Engine> engine, std::filesystem::path folder, Pick pick);

// F19 to F24 as hotkeys that report to that window.
std::unique_ptr<Grabber> hotkeys(HWND window);
// Takes nothing. A key is held while there is a held.txt in that folder.
std::function<std::unique_ptr<Grabber>(HWND)> simulatedGrabber(std::filesystem::path folder);

}  // namespace tl
