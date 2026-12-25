#include "app/tool_list.h"

#include <commctrl.h>

#include <algorithm>

#include "app/controls.h"
#include "app/labels.h"
#include "app/resource.h"
#include "app/theme.h"
#include "tools/tool.h"

namespace tl {
namespace {

enum Part { kName, kState, kButton, kUnder };
constexpr size_t kMostRows = 5;  // seen at once

// In dialog units.
constexpr int kRow = 17, kNote = 9, kLeft = 4, kGap = 4, kButtonWidth = 54, kLine = 9;
constexpr int kNarrowest = 52, kWidest = 70;  // the names

int idOf(size_t tool, Part part) { return IDC_TOOL + static_cast<int>(tool) * IDC_TOOL_SPAN + part; }

// The second line of a tool that does not wait for its user.
std::wstring cannotReport(const Tool &tool) {
    return *tool.cannotReport ? L"Cannot report \"" + std::wstring(tool.cannotReport) + L"\"" : L"";
}

}  // namespace

void ToolList::registerClass(HINSTANCE instance) {
    WNDCLASSW kind{};
    kind.lpfnWndProc = proc;
    kind.hInstance = instance;
    kind.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    kind.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    kind.lpszClassName = L"" TOOL_LIST_CLASS;
    RegisterClassW(&kind);  // it is there already the next time
}

void ToolList::build(HINSTANCE instance, HWND list, const std::vector<size_t> &order) {
    list_ = list;
    top_ = wheel_ = 0;
    rows_.clear();
    SetWindowLongPtrW(list_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
    const auto add = [&](const wchar_t *kind, const std::wstring &text, DWORD style, int id) {
        return CreateWindowExW(0, kind, text.c_str(), WS_CHILD | WS_VISIBLE | style, 0, 0, 0, 0, list_,
                               reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), instance, nullptr);
    };
    for (const size_t i : order) {
        const Tool &tool = *allTools()[i];
        Row row{};
        row.tool = i;
        row.name = add(L"Static", tool.name, SS_NOPREFIX | SS_ENDELLIPSIS, idOf(i, kName));
        row.state = add(L"Static", L"", SS_NOPREFIX | SS_ENDELLIPSIS, idOf(i, kState));
        row.button = add(L"Button", L"Connect", BS_PUSHBUTTON | BS_NOTIFY | WS_TABSTOP, idOf(i, kButton));
        SetWindowSubclass(row.button, keys, 0, reinterpret_cast<DWORD_PTR>(this));
        if (*tool.cannotReport || tool.acceptNote)
            row.under = add(L"Static", cannotReport(tool), SS_NOPREFIX | SS_ENDELLIPSIS, idOf(i, kUnder));
        rows_.push_back(row);
    }
}

RECT ToolList::pixels(int x, int y, int width, int height) const {
    RECT r{x, y, x + width, y + height};
    MapDialogRect(GetParent(list_), &r);
    return r;
}

int ToolList::wantedHeight() const {
    int height = 0;
    for (size_t i = 0; i < std::min(rows_.size(), kMostRows); i++) height += rows_[i].under ? kRow + kNote : kRow;
    return pixels(0, 0, 0, height).bottom;
}

// As wide as the longest name needs, within limits.
int ToolList::nameWidth() const {
    const HDC dc = GetDC(list_);
    const HGDIOBJ before = SelectObject(dc, reinterpret_cast<HFONT>(SendMessageW(GetParent(list_), WM_GETFONT, 0, 0)));
    int widest = 0;
    for (const Row &row : rows_) {
        const std::wstring_view name = allTools()[row.tool]->name;
        SIZE size{};
        GetTextExtentPoint32W(dc, name.data(), static_cast<int>(name.size()), &size);
        widest = std::max(widest, static_cast<int>(size.cx) + 1);
    }
    SelectObject(dc, before);
    ReleaseDC(list_, dc);
    return std::clamp(widest, static_cast<int>(pixels(0, 0, kNarrowest, 0).right),
                      static_cast<int>(pixels(0, 0, kWidest, 0).right));
}

void ToolList::layOut() {
    const auto first = std::ranges::find_if(rows_, [this](const Row &row) { return row.bottom > top_; });
    const int into = first == rows_.end() ? 0 : top_ - first->top;
    const int before = first == rows_.end() ? 1 : first->bottom - first->top;
    int down = 0;
    for (Row &row : rows_) {
        row.top = pixels(0, down, 0, 0).top;
        down += row.under ? kRow + kNote : kRow;
        row.bottom = pixels(0, down, 0, 0).top;
    }
    RECT inside{};
    GetClientRect(list_, &inside);
    const int all = rows_.empty() ? 0 : rows_.back().bottom;
    if (first != rows_.end()) top_ = first->top + MulDiv(into, first->bottom - first->top, before);
    top_ = std::clamp(top_, 0, std::max(0, all - static_cast<int>(inside.bottom)));
    SCROLLINFO bar{};
    bar.cbSize = sizeof bar;
    bar.fMask = SIF_ALL;
    bar.nMax = std::max(0, all - 1);
    bar.nPage = static_cast<UINT>(inside.bottom);
    bar.nPos = top_;
    SetScrollInfo(list_, SB_VERT, &bar, TRUE);  // which takes the bar away if all is seen
    GetClientRect(list_, &inside);

    const auto font = SendMessageW(GetParent(list_), WM_GETFONT, 0, 0);
    const auto place = [&](HWND control, int left, int top, int right, int height) {
        SendMessageW(control, WM_SETFONT, static_cast<WPARAM>(font), FALSE);
        SetWindowPos(control, nullptr, left, top - top_, std::max(0, right - left), height,
                     SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS);
    };
    const RECT text = pixels(kLeft, 3, kGap, kLine), button = pixels(0, 0, kButtonWidth, 14);
    const int gap = text.right - text.left, line = text.bottom - text.top;
    const int right = inside.right - (all > inside.bottom ? gap / 2 : 0);  // clear of the bar
    const int state = text.left + nameWidth() + gap / 2, buttonLeft = right - button.right;
    for (const Row &row : rows_) {
        place(row.name, text.left, row.top + text.top, state - gap / 2, line);
        place(row.state, state, row.top + text.top, buttonLeft - gap, line);
        place(row.button, buttonLeft, row.top, right, button.bottom);
        if (row.under) place(row.under, state, row.top + pixels(0, kRow - 2, 0, 0).top, right, line);
    }
    InvalidateRect(list_, nullptr, TRUE);
    const auto focused = std::ranges::find(rows_, GetFocus(), &Row::button);
    if (focused != rows_.end()) show(*focused);
}

bool ToolList::refresh(const std::vector<std::pair<Link, std::string>> &links,
                       const std::vector<std::optional<bool>> &accepted,
                       const std::map<std::string, double> &secondsSinceHeard) {
    bool changed = false;
    for (const Row &row : rows_) {
        const Tool &tool = *allTools()[row.tool];
        const auto &[link, problem] = links[row.tool];
        const auto found = secondsSinceHeard.find(std::string(tool.hook->id));
        const auto heard = found == secondsSinceHeard.end() ? std::nullopt : std::optional(found->second);
        // One that is heard from has accepted them, whatever its files seem to say.
        const bool waits = link == Link::Connected && accepted[row.tool] == false && !heard;
        setText(row.state, tool_row_text(link, problem, heard, waits ? tool.name : nullptr));
        if (row.under) setText(row.under, waits && tool.acceptNote ? tool.acceptNote : cannotReport(tool));
        changed |= setText(row.button, link == Link::Connected ? L"Disconnect" : L"Connect");
    }
    return changed;
}

std::optional<size_t> ToolList::toolOf(int id) const {
    for (const Row &row : rows_)
        if (id == idOf(row.tool, kButton)) return row.tool;
    return std::nullopt;
}

std::vector<std::pair<HWND, std::wstring>> ToolList::buttonNames() const {
    std::vector<std::pair<HWND, std::wstring>> names;
    for (const Row &row : rows_) names.emplace_back(row.button, textOf(row.button) + L" " + allTools()[row.tool]->name);
    return names;
}

void ToolList::scrollTo(int top) {
    SCROLLINFO bar{};
    bar.cbSize = sizeof bar;
    bar.fMask = SIF_POS;
    bar.nPos = top;
    SetScrollInfo(list_, SB_VERT, &bar, TRUE);
    GetScrollInfo(list_, SB_VERT, &bar);  // within its limits now
    const int moved = top_ - bar.nPos;
    if (!moved) return;
    top_ = bar.nPos;
    ScrollWindowEx(list_, 0, moved, nullptr, nullptr, nullptr, nullptr,
                   SW_SCROLLCHILDREN | SW_INVALIDATE | SW_ERASE);
    UpdateWindow(list_);
}

void ToolList::show(const Row &row) {
    RECT inside{};
    GetClientRect(list_, &inside);
    if (row.top < top_) scrollTo(row.top);
    else if (row.bottom > top_ + inside.bottom) scrollTo(row.bottom - inside.bottom);
}

bool ToolList::message(UINT message, WPARAM wParam) {
    RECT inside{};
    GetClientRect(list_, &inside);
    const int line = pixels(0, 0, 0, kLine).bottom, page = std::max(line, static_cast<int>(inside.bottom) - line);
    if (message == WM_VSCROLL) {
        SCROLLINFO bar{};
        bar.cbSize = sizeof bar;
        bar.fMask = SIF_TRACKPOS;
        switch (LOWORD(wParam)) {
            case SB_LINEUP: scrollTo(top_ - line); break;
            case SB_LINEDOWN: scrollTo(top_ + line); break;
            case SB_PAGEUP: scrollTo(top_ - page); break;
            case SB_PAGEDOWN: scrollTo(top_ + page); break;
            case SB_TOP: scrollTo(0); break;
            case SB_BOTTOM: scrollTo(rows_.empty() ? 0 : rows_.back().bottom); break;
            case SB_THUMBTRACK:
            case SB_THUMBPOSITION:
                GetScrollInfo(list_, SB_VERT, &bar);
                scrollTo(bar.nTrackPos);
                break;
        }
        return true;
    }
    if (message == WM_MOUSEWHEEL) {
        UINT lines = 3;
        SystemParametersInfoW(SPI_GETWHEELSCROLLLINES, 0, &lines, 0);
        const int notch = lines == WHEEL_PAGESCROLL ? page : std::min(static_cast<int>(lines) * line, page);
        wheel_ += GET_WHEEL_DELTA_WPARAM(wParam) * notch;
        scrollTo(top_ - wheel_ / WHEEL_DELTA);
        wheel_ %= WHEEL_DELTA;
        return true;
    }
    if (message == WM_COMMAND && HIWORD(wParam) == BN_SETFOCUS) {
        // Not under a mouse button that is down: the row would move away from the click.
        if (GetKeyState(VK_LBUTTON) < 0) return true;
        const auto tool = toolOf(LOWORD(wParam));
        for (const Row &row : rows_)
            if (row.tool == tool) show(row);
        return true;
    }
    return false;
}

// From the button that has the focus to another one. Tab does it too, one at a time.
bool ToolList::go(HWND from, WPARAM key) {
    const auto row = std::ranges::find(rows_, from, &Row::button) - rows_.begin();
    const auto last = std::ssize(rows_) - 1, page = static_cast<ptrdiff_t>(kMostRows) - 1;
    ptrdiff_t to = 0;
    switch (key) {
        case VK_UP: to = row - 1; break;
        case VK_DOWN: to = row + 1; break;
        case VK_PRIOR: to = row - page; break;
        case VK_NEXT: to = row + page; break;
        case VK_HOME: break;
        case VK_END: to = last; break;
        default: return false;
    }
    const HWND button = rows_[static_cast<size_t>(std::clamp<ptrdiff_t>(to, 0, last))].button;
    SendMessageW(GetParent(list_), WM_NEXTDLGCTL, reinterpret_cast<WPARAM>(button), TRUE);
    return true;
}

LRESULT CALLBACK ToolList::keys(HWND button, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR id, DWORD_PTR data) {
    if (message == WM_NCDESTROY) RemoveWindowSubclass(button, keys, id);
    if (message == WM_GETDLGCODE) return DefSubclassProc(button, message, wParam, lParam) | DLGC_WANTARROWS;
    if (message == WM_KEYDOWN && reinterpret_cast<ToolList *>(data)->go(button, wParam)) return 0;
    return DefSubclassProc(button, message, wParam, lParam);
}

LRESULT CALLBACK ToolList::proc(HWND list, UINT message, WPARAM wParam, LPARAM lParam) {
    if (auto *self = reinterpret_cast<ToolList *>(GetWindowLongPtrW(list, GWLP_USERDATA))) {
        if (message == WM_NCDESTROY) {
            SetWindowLongPtrW(list, GWLP_USERDATA, 0);
            self->list_ = nullptr;
            self->rows_.clear();
        } else if (self->message(message, wParam)) {
            return 0;
        } else if (message == WM_COMMAND) {
            return SendMessageW(GetParent(list), message, wParam, lParam);
        }
    }
    if (const auto result = themeMessage(list, message, wParam, lParam)) return *result;
    return DefWindowProcW(list, message, wParam, lParam);
}

}  // namespace tl
