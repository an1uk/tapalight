// When the windows are dark, and whether what is drawn in them can be read.
#include "app/theme.h"
#include "check.h"

#include <algorithm>
#include <cmath>

using namespace tl;

namespace {

double part(int value) {
    const double c = value / 255.0;
    return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
}

double lightness(COLORREF c) {
    return 0.2126 * part(GetRValue(c)) + 0.7152 * part(GetGValue(c)) + 0.0722 * part(GetBValue(c));
}

// As WCAG 2 has it.
double contrast(COLORREF a, COLORREF b) {
    const double x = lightness(a), y = lightness(b);
    return (std::max(x, y) + 0.05) / (std::min(x, y) + 0.05);
}

}  // namespace

TEST(contrast_is_worked_out_as_wcag_does) {
    CHECK(std::abs(contrast(RGB(0, 0, 0), RGB(255, 255, 255)) - 21) < 0.001);
    CHECK(std::abs(contrast(RGB(0x76, 0x76, 0x76), RGB(255, 255, 255)) - 4.54) < 0.01);
}

TEST(windows_are_dark_only_if_asked_for_with_all_there_and_no_high_contrast) {
    for (const bool dark : {false, true})
        for (const bool highContrast : {false, true})
            for (const bool able : {false, true})
                CHECK(drawnDark({dark, highContrast, able}) == (dark && !highContrast && able));
    CHECK(!drawnDark({}));  // nothing said
}

TEST(dark_text_can_be_read_on_each_of_its_backgrounds) {
    for (const COLORREF ground : {kDark.back, kDark.field, kDark.button, kDark.hot, kDark.pressed})
        CHECK(contrast(kDark.text, ground) >= 4.5);
    CHECK(contrast(kDark.link, kDark.back) >= 4.5);
    CHECK(contrast(kDark.markedText, kDark.marked) >= 4.5);
}

TEST(dark_disabled_text_can_be_told_from_its_background) {
    for (const COLORREF ground : {kDark.back, kDark.field, kDark.button}) CHECK(contrast(kDark.disabled, ground) >= 3);
    CHECK(contrast(kDark.disabled, kDark.button) < contrast(kDark.text, kDark.button) / 2);  // and from what is not
}

TEST(dark_edges_and_the_focus_mark_can_be_seen) {
    for (const COLORREF ground : {kDark.back, kDark.field, kDark.button, kDark.hot, kDark.pressed}) {
        CHECK(contrast(kDark.edge, ground) >= 3);
        CHECK(contrast(kDark.focus, ground) >= 3);
    }
    CHECK(contrast(kDark.disabledEdge, kDark.back) >= 3);
    CHECK(contrast(kDark.accent, kDark.back) >= 3);
}
