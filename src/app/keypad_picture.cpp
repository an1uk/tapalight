#include "app/keypad_picture.h"

#include <commctrl.h>

#include <algorithm>
#include <cmath>
#include <optional>

#include "app/controls.h"
#include "app/resource.h"
#include "app/theme.h"

namespace tl {
namespace {

enum Control { kLeft, kMiddle, kRight, kPress, kTurn };

// A pen and a fill for the shapes drawn while it lives. With no fill they are outlines.
class Ink {
public:
    Ink(HDC dc, COLORREF edge, int width, std::optional<COLORREF> face, int style = PS_INSIDEFRAME)
        : dc_(dc), pen_(CreatePen(style, style == PS_INSIDEFRAME ? width : 1, edge)),
          penBefore_(SelectObject(dc, pen_)),
          brushBefore_(SelectObject(dc, GetStockObject(face ? DC_BRUSH : NULL_BRUSH))) {
        if (face) SetDCBrushColor(dc, *face);
        SetBkMode(dc, TRANSPARENT);
    }
    ~Ink() {
        SelectObject(dc_, penBefore_);
        SelectObject(dc_, brushBefore_);
        DeleteObject(pen_);
    }
    Ink(const Ink &) = delete;
    Ink &operator=(const Ink &) = delete;

private:
    HDC dc_;
    HPEN pen_;
    HGDIOBJ penBefore_, brushBefore_;
};

void fill(HDC dc, const RECT &r, COLORREF colour) {
    SetDCBrushColor(dc, colour);
    FillRect(dc, &r, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
}

RECT inset(RECT r, int x, int y) {
    InflateRect(&r, -x, -y);
    return r;
}

// In the middle of the room, on as many lines as it has, or on one.
void words(HDC dc, HFONT font, const std::wstring &text, RECT room, COLORREF colour, bool oneLine) {
    if (room.right <= room.left || room.bottom <= room.top) return;
    const HGDIOBJ before = SelectObject(dc, font);
    SetTextColor(dc, colour);
    SetBkMode(dc, TRANSPARENT);
    const UINT format = DT_CENTER | DT_NOPREFIX | DT_END_ELLIPSIS |
                        (oneLine ? DT_SINGLELINE | DT_VCENTER : DT_WORDBREAK | DT_EDITCONTROL);
    if (!oneLine) {
        RECT needed = room;
        const int height = DrawTextW(dc, text.c_str(), -1, &needed, format | DT_CALCRECT);
        if (const int spare = static_cast<int>(room.bottom - room.top) - height; spare > 0) {
            room.top += spare / 2;
            room.bottom = room.top + height;
        }
    }
    DrawTextW(dc, text.c_str(), -1, &room, format);
    SelectObject(dc, before);
}

// Two arrows around the upper part of a ring, one on each side and both pointing down: it turns either way.
void arrows(HDC dc, POINT centre, double radius, double size, int width, COLORREF colour) {
    constexpr double kFrom = 62, kTo = 24, kPi = 3.14159265358979;  // degrees above the horizon
    const Ink ink(dc, colour, width, colour);
    for (const int side : {-1, 1}) {
        const auto at = [&](double degrees, double out, double along) {
            const double angle = degrees * kPi / 180, c = std::cos(angle), s = std::sin(angle);
            // Out from the centre, and along the way the arrow goes.
            return POINT{static_cast<LONG>(std::lround(centre.x + side * ((radius + out) * c + along * s))),
                         static_cast<LONG>(std::lround(centre.y - (radius + out) * s + along * c))};
        };
        POINT line[6];
        for (int i = 0; i < 6; i++) line[i] = at(kFrom + (kTo - kFrom) * i / 5, 0, 0);
        Polyline(dc, line, 6);
        const POINT head[3] = {at(kTo, 0, size), at(kTo, size * 0.6, 0), at(kTo, -size * 0.6, 0)};
        Polygon(dc, head, 3);
    }
}

}  // namespace

void KeypadPicture::registerClass(HINSTANCE instance) {
    WNDCLASSW kind{};
    kind.lpfnWndProc = proc;
    kind.hInstance = instance;
    kind.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    kind.lpszClassName = L"" KEYPAD_CLASS;
    RegisterClassW(&kind);  // it is there already the next time
}

int KeypadPicture::controlOf(int id) { return id >= IDC_KEYCAP && id < IDC_KEYCAP + kControls ? id - IDC_KEYCAP : -1; }

void KeypadPicture::build(HINSTANCE instance, HWND picture) {
    picture_ = picture;
    shown_ = {};
    SetWindowLongPtrW(picture_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
    for (int control = 0; control < kControls; control++) {
        // The first begins a group, so that only one of them is a stop for Tab.
        const DWORD style = WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | BS_NOTIFY | (control ? 0 : WS_GROUP | WS_TABSTOP);
        const HWND cap = CreateWindowExW(0, L"Button", L"", style, 0, 0, 0, 0, picture_,
                                         reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_KEYCAP + control)), instance,
                                         nullptr);
        SetWindowSubclass(cap, keys, 0, reinterpret_cast<DWORD_PTR>(this));
        caps_[static_cast<size_t>(control)] = cap;
    }
    layOut();
}

void KeypadPicture::layOut() {
    if (!picture_ || !caps_[0]) return;
    RECT inside{};
    GetClientRect(picture_, &inside);
    shape_ = keypadShape(inside.right, inside.bottom);
    const Box boxes[kControls] = {shape_.keys[0], shape_.keys[1], shape_.keys[2], shape_.press, shape_.turn};
    for (int control = 0; control < kControls; control++) {
        const Box &box = boxes[control];
        SetWindowPos(cap(control), nullptr, box.left, box.top, box.width(), box.height(),
                     SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS);
    }
    // The dial's two are round, and the ring has a hole where the other is. Windows keeps a region it is given.
    const Box &turn = shape_.turn, &press = shape_.press, &plate = shape_.plate;
    const int left = press.left - turn.left, top = press.top - turn.top;
    SetWindowRgn(cap(kPress), CreateEllipticRgn(0, 0, press.width() + 1, press.height() + 1), TRUE);
    const HRGN ring = CreateEllipticRgn(0, 0, turn.width() + 1, turn.height() + 1);
    const HRGN foot = CreateRectRgn(plate.left - turn.left, plate.top - turn.top, plate.right - turn.left,
                                    plate.bottom - turn.top);
    const HRGN hole = CreateEllipticRgn(left, top, left + press.width() + 1, top + press.height() + 1);
    CombineRgn(ring, ring, foot, RGN_OR);
    CombineRgn(ring, ring, hole, RGN_DIFF);
    DeleteObject(foot);
    DeleteObject(hole);
    SetWindowRgn(cap(kTurn), ring, TRUE);
    InvalidateRect(picture_, nullptr, TRUE);
}

void KeypadPicture::show(const Shown &shown) {
    if (!picture_ || shown == shown_) return;
    shown_ = shown;
    for (int control = 0; control < kControls; control++) {
        const HWND button = cap(control);
        setText(button, shown_.names[static_cast<size_t>(control)]);
        // Tab stops at the one that is being set; the arrow keys go to the others.
        const LONG_PTR style = GetWindowLongPtrW(button, GWL_STYLE);
        const bool stop = control == (shown_.chosen < 0 ? 0 : shown_.chosen);
        SetWindowLongPtrW(button, GWL_STYLE, stop ? style | WS_TABSTOP : style & ~static_cast<LONG_PTR>(WS_TABSTOP));
        if ((IsWindowEnabled(button) != FALSE) == shown_.preview) EnableWindow(button, !shown_.preview);
        InvalidateRect(button, nullptr, FALSE);
    }
}

// What is behind the caps: the window, and on it the keypad's body.
void KeypadPicture::ground(HDC dc) const {
    const PictureColours colours = pictureColours();
    RECT all{};
    GetClientRect(picture_, &all);
    fill(dc, all, colours.around);
    const Box &body = shape_.body;
    const int unit = std::max(1, MulDiv(1, static_cast<int>(GetDpiForWindow(picture_)), 96));
    const Ink ink(dc, colours.bodyEdge, unit, colours.body);
    const int corner = body.height() / 4;
    RoundRect(dc, body.left, body.top, body.right, body.bottom, corner, corner);
}

// On the screen Windows keeps a cap within its region. It does not when the window is printed, and the dial's two
// lie one in the other, so each is kept within its own here as well.
void KeypadPicture::draw(const DRAWITEMSTRUCT &item) const {
    if (controlOf(static_cast<int>(item.CtlID)) < 0) return;
    const int before = SaveDC(item.hDC);
    const HRGN region = CreateRectRgn(0, 0, 0, 0);
    if (const int kind = GetWindowRgn(item.hwndItem, region); kind != ERROR && kind != NULLREGION) {
        POINT origin{0, 0};  // where the cap is in what is drawn on, which for a print is the whole window
        LPtoDP(item.hDC, &origin, 1);
        OffsetRgn(region, origin.x, origin.y);
        ExtSelectClipRgn(item.hDC, region, RGN_AND);
    }
    paint(item);
    RestoreDC(item.hDC, before);
    DeleteObject(region);
}

void KeypadPicture::paint(const DRAWITEMSTRUCT &item) const {
    const int control = controlOf(static_cast<int>(item.CtlID));
    const PictureColours colours = pictureColours();
    const HDC dc = item.hDC;
    const RECT all = item.rcItem;
    const int width = all.right, height = all.bottom;
    const bool lit = control == shown_.lit, chosen = control == shown_.chosen && !shown_.preview;
    const bool focused = item.itemState & ODS_FOCUS && !(item.itemState & ODS_NOFOCUSRECT);
    const COLORREF face = lit ? colours.marked : colours.cap;
    const COLORREF text = lit ? colours.markedText : shown_.preview ? colours.muted : colours.text;
    const COLORREF edge = chosen ? colours.chosen : colours.capEdge;
    const int unit = std::max(1, MulDiv(1, static_cast<int>(GetDpiForWindow(picture_)), 96));
    const int line = chosen ? 3 * unit : unit;
    const int style = shown_.preview ? PS_DASH : PS_INSIDEFRAME;  // what is only offered has a broken edge
    const int down = item.itemState & ODS_SELECTED ? unit : 0;    // under the mouse button
    const auto font = reinterpret_cast<HFONT>(SendMessageW(GetParent(picture_), WM_GETFONT, 0, 0));
    const std::wstring &caption = shown_.words[static_cast<size_t>(control)];
    const int gap = line + 2 * unit;  // from the edge to the mark of the focus

    fill(dc, all, colours.body);
    if (control == kTurn) {
        const Box &turn = shape_.turn, &press = shape_.press, &plate = shape_.plate;
        const RECT hole = inset({press.left - turn.left, press.top - turn.top, press.right - turn.left,
                                 press.bottom - turn.top}, -2 * unit, -2 * unit);
        {
            const Ink ink(dc, edge, line, face, style);
            Ellipse(dc, 0, 0, width, width);
        }
        {
            const Ink ink(dc, edge, unit, colours.body, style);
            Ellipse(dc, hole.left, hole.top, hole.right, hole.bottom);
        }
        if (focused) {  // around the ring: the plate has no room for it beside its word
            const Ink ink(dc, lit ? colours.markedText : colours.focus, unit, std::nullopt, PS_DOT);
            Ellipse(dc, gap, gap, width - gap, width - gap);
        }
        const double outer = width / 2.0, inner = (hole.right - hole.left) / 2.0;
        if (outer - inner >= 10 * unit)
            arrows(dc, {width / 2, width / 2}, (outer + inner) / 2, (outer - inner) / 4, unit, text);
        const RECT foot{plate.left - turn.left, plate.top - turn.top, plate.right - turn.left, plate.bottom - turn.top};
        {
            const Ink ink(dc, edge, line, face, style);
            const int corner = static_cast<int>(foot.bottom - foot.top) / 2;
            RoundRect(dc, foot.left, foot.top, foot.right, foot.bottom, corner, corner);
        }
        RECT room = inset(foot, gap + unit, 0);
        OffsetRect(&room, down, down);
        words(dc, font, caption, room, text, true);
        return;
    }
    const bool round = control == kPress;
    const int corner = height / 4;
    {
        const Ink ink(dc, edge, line, face, style);
        if (round) Ellipse(dc, 0, 0, width, height);
        else RoundRect(dc, 0, 0, width, height, corner, corner);
    }
    // A circle has less room for words than its box.
    RECT room = round ? inset(all, width / 7, height / 5) : inset(all, gap + unit, gap + unit);
    OffsetRect(&room, down, down);
    words(dc, font, caption, room, text, false);
    if (focused) {
        const Ink ink(dc, lit ? colours.markedText : colours.focus, unit, std::nullopt, PS_DOT);
        const RECT mark = inset(all, gap, gap);
        if (round) Ellipse(dc, mark.left, mark.top, mark.right, mark.bottom);
        else RoundRect(dc, mark.left, mark.top, mark.right, mark.bottom, corner - gap, corner - gap);
    }
}

// From the cap that has the focus to another one.
bool KeypadPicture::go(HWND from, WPARAM key) {
    const auto at = static_cast<int>(std::ranges::find(caps_, from) - caps_.begin());
    int to = 0;
    switch (key) {
        case VK_LEFT:
        case VK_UP: to = at - 1; break;
        case VK_RIGHT:
        case VK_DOWN: to = at + 1; break;
        case VK_HOME: break;
        case VK_END: to = kControls - 1; break;
        default: return false;
    }
    SendMessageW(GetParent(picture_), WM_NEXTDLGCTL, reinterpret_cast<WPARAM>(cap(std::clamp(to, 0, kControls - 1))),
                 TRUE);
    return true;
}

LRESULT CALLBACK KeypadPicture::keys(HWND cap, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR id,
                                     DWORD_PTR data) {
    if (message == WM_NCDESTROY) RemoveWindowSubclass(cap, keys, id);
    // A button that its owner draws would first fill all of its box, and with it the cap inside the dial's ring.
    if (message == WM_ERASEBKGND) return TRUE;
    if (message == WM_GETDLGCODE) return DefSubclassProc(cap, message, wParam, lParam) | DLGC_WANTARROWS;
    if (message == WM_KEYDOWN && reinterpret_cast<KeypadPicture *>(data)->go(cap, wParam)) return 0;
    return DefSubclassProc(cap, message, wParam, lParam);
}

LRESULT CALLBACK KeypadPicture::proc(HWND picture, UINT message, WPARAM wParam, LPARAM lParam) {
    if (auto *self = reinterpret_cast<KeypadPicture *>(GetWindowLongPtrW(picture, GWLP_USERDATA))) {
        switch (message) {
            case WM_NCDESTROY:
                SetWindowLongPtrW(picture, GWLP_USERDATA, 0);
                self->picture_ = nullptr;
                self->caps_ = {};
                break;
            case WM_SIZE:
                self->layOut();
                return 0;
            case WM_ERASEBKGND:
                self->ground(reinterpret_cast<HDC>(wParam));
                return TRUE;
            case WM_DRAWITEM:
                self->draw(*reinterpret_cast<const DRAWITEMSTRUCT *>(lParam));
                return TRUE;
            case WM_COMMAND:
                return SendMessageW(GetParent(picture), message, wParam, lParam);
        }
    }
    if (const auto result = themeMessage(picture, message, wParam, lParam)) return *result;
    return DefWindowProcW(picture, message, wParam, lParam);
}

}  // namespace tl
