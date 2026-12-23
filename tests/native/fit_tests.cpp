// How the settings window shares out the height a screen has.
#include "app/fit.h"
#include "check.h"

using namespace tl;

namespace {

// In pixels at 200 %, where a dialog unit is 4 of them, with a title bar and borders of 67: what the window is high.
struct At200 {
    Heights heights;
    int window;
};
At200 at200(int workArea, int wantedList) {
    constexpr int kUnit = 4, kElse = 67 + (249 - 43 - 34) * kUnit;
    const Heights heights = shareHeight(workArea - kElse, wantedList * kUnit, 43 * kUnit, 34 * kUnit, 13 * kUnit);
    return {heights, kElse + heights.list + heights.problem};
}

}  // namespace

TEST(all_get_what_they_want_if_there_is_room) {
    CHECK(shareHeight(500, 120, 80, 60, 25) == Heights{120, 60});
    CHECK(shareHeight(180, 120, 80, 60, 25) == Heights{120, 60});
}

TEST(the_list_gives_way_first_and_then_the_problems) {
    CHECK(shareHeight(150, 120, 80, 60, 25) == Heights{90, 60});
    CHECK(shareHeight(140, 120, 80, 60, 25) == Heights{80, 60});
    CHECK(shareHeight(110, 120, 80, 60, 25) == Heights{80, 30});
    CHECK(shareHeight(50, 120, 80, 60, 25) == Heights{80, 25});  // no less can be used
}

TEST(a_list_shorter_than_the_least_is_as_high_as_that) {
    CHECK(shareHeight(500, 17, 80, 60, 25) == Heights{80, 60});
}

TEST(at_200_percent_the_window_fits_above_the_taskbar_of_a_1080_pixel_screen) {
    for (const int list : {43, 5 * 26}) CHECK(at200(1080 - 96, list).window <= 1080 - 96);
    CHECK(at200(2160 - 96, 5 * 26).heights == Heights{5 * 26 * 4, 34 * 4});
}
