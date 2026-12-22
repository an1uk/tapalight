#include <algorithm>

#include "actions/action.h"

namespace tl {

namespace none { extern const std::span<const Action> actions; }
namespace ai { extern const std::span<const Action> actions; }
namespace keyboard { extern const std::span<const Action> actions; }
namespace open { extern const std::span<const Action> actions; }
namespace media { extern const std::span<const Action> actions; }
namespace windows { extern const std::span<const Action> actions; }

std::span<const Action *const> allActions() {
    static const std::vector<const Action *> all = [] {
        std::vector<const Action *> list;
        for (const auto &kind : {none::actions, ai::actions, keyboard::actions, open::actions, media::actions,
                                 windows::actions})
            for (const Action &action : kind) list.push_back(&action);
        return list;
    }();
    return all;
}

const Action &findAction(std::string_view id, Kind kind) {
    const auto all = allActions();
    const auto find = [&](std::string_view wanted) {
        return std::ranges::find_if(all, [&](const Action *a) { return a->id == wanted && a->kind == kind; });
    };
    const auto found = find(id);
    return **(found != all.end() ? found : find("own"));
}

const Binding &bindingOf(const Keys &keys, int key) {
    switch (static_cast<Control>(key)) {
        case Control::Right: return keys.right;
        case Control::Middle: return keys.middle;
        case Control::Left: return keys.left;
        case Control::Press: return keys.press;
        case Control::TurnLeft: case Control::TurnRight: break;
    }
    return keys.turn;
}

const Action &actionOf(const Keys &keys, int key) {
    return findAction(bindingOf(keys, key).action, key < static_cast<int>(Control::TurnLeft) ? Kind::Key : Kind::Turn);
}

// "none" too needs the neutral key, or the control would do what it does by itself.
KeyWishes wishesFor(const Keys &keys) {
    KeyWishes wishes;
    for (int key = 0; key < kKeys; key++) {
        const Action &action = actionOf(keys, key);
        wishes[key] = {action.id != "own", action.media[key == static_cast<int>(Control::TurnRight)]};
    }
    return wishes;
}

}  // namespace tl
