// Where the parts of the keypad's picture are, whatever room it is given.
#include <cstdlib>
#include <utility>
#include <vector>

#include "app/keypad_shape.h"
#include "check.h"

using namespace tl;

namespace {

// The room the picture has in the window at 100 %, at 150 %, at 250 %, and when it is narrow or low.
constexpr std::pair<int, int> kRooms[] = {{430, 112}, {645, 168}, {1075, 280}, {300, 112}, {430, 70}};

constexpr bool within(const Box &inner, const Box &outer) {
    return inner.left >= outer.left && inner.top >= outer.top && inner.right <= outer.right &&
           inner.bottom <= outer.bottom;
}

constexpr bool apart(const Box &a, const Box &b) {
    return a.right <= b.left || b.right <= a.left || a.bottom <= b.top || b.bottom <= a.top;
}

std::vector<Box> controls(const KeypadShape &shape) {
    return {shape.keys[0], shape.keys[1], shape.keys[2], shape.turn};
}

}  // namespace

TEST(The_keypads_parts_lie_inside_its_body_and_the_body_inside_the_room) {
    for (const auto &[width, height] : kRooms) {
        const KeypadShape shape = keypadShape(width, height);
        CHECK(within(shape.body, {0, 0, width, height}));
        for (const Box &part : controls(shape)) CHECK(within(part, shape.body));
        CHECK(within(shape.press, shape.turn));
    }
}

TEST(The_keys_and_the_dial_stand_apart_and_from_left_to_right_as_on_the_keypad) {
    for (const auto &[width, height] : kRooms) {
        const auto parts = controls(keypadShape(width, height));
        for (size_t a = 0; a < parts.size(); a++)
            for (size_t b = a + 1; b < parts.size(); b++) {
                CHECK(apart(parts[a], parts[b]));
                CHECK(parts[a].right < parts[b].left);
            }
    }
}

TEST(The_keys_are_alike_and_everything_is_on_one_line) {
    for (const auto &[width, height] : kRooms) {
        const KeypadShape shape = keypadShape(width, height);
        for (const Box &key : shape.keys) {
            CHECK(key.width() == shape.keys[0].width() && key.height() == shape.keys[0].height());
            CHECK(key.top == shape.keys[0].top);
        }
        const int middle = shape.keys[0].top + shape.keys[0].bottom;
        CHECK(std::abs(shape.turn.top + shape.turn.bottom - middle) <= 1);
        CHECK(std::abs(shape.body.top + shape.body.bottom - middle) <= 1);
    }
}

TEST(The_dial_is_round_and_its_press_is_in_the_middle_of_its_ring) {
    for (const auto &[width, height] : kRooms) {
        const KeypadShape shape = keypadShape(width, height);
        CHECK(shape.turn.width() == shape.turn.height());
        CHECK(shape.press.width() == shape.press.height());
        CHECK(std::abs(shape.turn.left + shape.turn.right - shape.press.left - shape.press.right) <= 1);
        CHECK(std::abs(shape.turn.top + shape.turn.bottom - shape.press.top - shape.press.bottom) <= 1);
    }
}

TEST(The_dials_turn_has_a_plate_for_its_words_below_the_part_that_is_pressed) {
    for (const auto &[width, height] : kRooms) {
        const KeypadShape shape = keypadShape(width, height);
        CHECK(within(shape.plate, shape.turn));
        CHECK(shape.plate.top >= shape.press.bottom);
        CHECK(shape.plate.width() > 0 && shape.plate.height() > 0);
    }
    const KeypadShape usual = keypadShape(430, 112);
    CHECK(usual.plate.height() >= 16);  // a line of the window's font
    CHECK(usual.plate.width() >= 60);   // "Undo, redo"
    const KeypadShape large = keypadShape(645, 168);
    CHECK(large.plate.height() >= 24);
}

TEST(Every_part_is_large_enough_to_click_and_the_ring_wide_enough_for_a_line) {
    for (const auto &[width, height] : kRooms) {
        const KeypadShape shape = keypadShape(width, height);
        for (const Box &key : shape.keys) CHECK(key.width() >= 24 && key.height() >= 24);
        CHECK(shape.press.width() >= 24);
        CHECK((shape.turn.width() - shape.press.width()) / 2 >= 12);
    }
    const KeypadShape usual = keypadShape(430, 112);
    CHECK(usual.keys[0].width() >= 70);  // "Go to session" in the window's font is about that wide
}

TEST(No_room_at_all_gives_parts_of_no_size_and_none_inside_out) {
    for (const auto &[width, height] : {std::pair{0, 0}, {5, 3}, {-10, 40}, {40, -10}}) {
        const KeypadShape shape = keypadShape(width, height);
        for (const Box &part : {shape.body, shape.keys[0], shape.keys[1], shape.keys[2], shape.turn, shape.press,
                                shape.plate})
            CHECK(part.width() >= 0 && part.height() >= 0);
    }
}
