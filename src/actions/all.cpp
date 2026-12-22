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

}  // namespace tl
