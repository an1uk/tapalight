// Where the parts of the keypad's picture are, for the room it has. No window here, so that the tests can reach it.
#pragma once
#include <array>

namespace tl {

struct Box {
    int left, top, right, bottom;
    constexpr int width() const { return right - left; }
    constexpr int height() const { return bottom - top; }
    bool operator==(const Box &) const = default;
};

// In pixels from the picture's top left corner. The keys are the left, the middle and the right one. The dial is the
// circle in `turn`: its ring is what turns, and the circle in `press`, in its middle, is what is pressed. A ring is too
// narrow for a word, so what turning does is written on `plate`, across the foot of the dial.
struct KeypadShape {
    Box body;
    std::array<Box, 3> keys;
    Box turn, press, plate;
};

// Three keys alike and the dial, on one line, in the middle of the room. Everything follows the room's height, so the
// picture is the same at every scale; a narrow room takes its width from the keys first and then from the dial.
constexpr KeypadShape keypadShape(int width, int height) {
    constexpr auto least = [](int a, int b) { return a < b ? a : b; };
    constexpr auto most = [](int a, int b) { return a > b ? a : b; };
    width = most(width, 0);
    height = most(height, 0);

    const int edge = (width >= 8 && height >= 8) ? 2 : 0;  // room for the body's own line
    const int pad = height / 14;                          // between the body's line and its parts
    const int gap = most(height / 11, 1);                 // between one part and the next
    const int tall = most(height - 2 * edge - 2 * pad, 0);
    const int wide = most(width - 2 * edge - 2 * pad - 3 * gap, 0);  // what the three keys and the dial share

    const int dial = least(tall, wide * 3 / 10);
    const int keyWide = (wide - dial) / 3;
    const int keyTall = least(tall, keyWide);
    const int ring = most(dial / 5, 12);
    const int centre = most(dial - 2 * ring, 0);

    KeypadShape shape{};
    shape.body = {edge, edge, width - edge, height - edge};
    if (shape.body.right < shape.body.left) shape.body.right = shape.body.left;
    if (shape.body.bottom < shape.body.top) shape.body.bottom = shape.body.top;

    int x = edge + pad + (wide - 3 * keyWide - dial) / 2;
    const int keyTop = edge + pad + (tall - keyTall) / 2;
    for (Box &key : shape.keys) {
        key = {x, keyTop, x + keyWide, keyTop + keyTall};
        x += keyWide + gap;
    }
    const int dialTop = edge + pad + (tall - dial) / 2;
    shape.turn = {x, dialTop, x + dial, dialTop + dial};
    const int inset = (dial - centre) / 2;
    shape.press = {x + inset, dialTop + inset, x + inset + centre, dialTop + inset + centre};
    shape.plate = {shape.turn.left, shape.press.bottom, shape.turn.right, shape.turn.bottom};
    return shape;
}

}  // namespace tl
