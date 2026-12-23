// How high the parts of the settings window are that can give way when the screen is low.
#pragma once
#include <algorithm>

namespace tl {

struct Heights {
    int list, problem;  // of the list of tools and of the box with the problems
    bool operator==(const Heights &) const = default;
};

// Shares room between the two. The list gives way first, and neither gets less than its least.
constexpr Heights shareHeight(int room, int wantedList, int leastList, int wholeProblem, int leastProblem) {
    return {std::max(leastList, std::min(wantedList, room - wholeProblem)),
            std::clamp(room - leastList, leastProblem, wholeProblem)};
}

}  // namespace tl
