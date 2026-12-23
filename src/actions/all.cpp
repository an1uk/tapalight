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

// An action that does nothing needs the neutral key as well, or the control would do what it does by itself.
KeyWishes wishesFor(const Keys &keys, const Scene &scene) {
    KeyWishes wishes;
    for (int key = 0; key < kKeys; key++) {
        const Action &action = actionOf(keys, key);
        if (action.id == "own") continue;
        Sent sent;
        if (action.sent) sent = action.sent(keys.dictation, scene);
        if (action.keys) {
            const Chord chord = action.keys(bindingOf(keys, key), key == static_cast<int>(Control::TurnRight));
            if (!chord.keys.empty()) sent = {.now = chord, .all = {chord}};
        }
        KeyWish &wish = wishes[key];
        wish.now = neutralKey(key);
        wish.realOnly = sent.realOnly;
        const auto offer = [&](const KeypadKey &one) {
            if (std::ranges::find(wish.keys, one) == wish.keys.end()) wish.keys.push_back(one);
        };
        // A key that depends on the app has the neutral one for all others. Any other has it only if a layout calls
        // for a key that Tapalight has to send.
        if (!action.keys || !sent.now || scene.layouts.empty()) offer(wish.now);
        for (const ScanCodes &layout : scene.layouts)
            for (const Chord &chord : sent.all) {
                const auto lent = keypadKey(chord, layout);
                if (lent || action.keys) offer(lent.value_or(neutralKey(key)));
            }
        if (!sent.now || scene.layouts.empty()) continue;
        wish.now = keypadKey(*sent.now, scene.layouts.front()).value_or(neutralKey(key));
    }
    return wishes;
}

}  // namespace tl
