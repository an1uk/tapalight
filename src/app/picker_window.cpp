#include "app/picker_window.h"

#include <algorithm>
#include <utility>

#include "app/theme.h"

namespace tl {
namespace {

constexpr const wchar_t *kClass = L"Tapalight.Picker";
constexpr size_t kMostRows = 8;
// In units of 1/96 inch.
constexpr int kWidth = 460, kMargin = 8, kGap = 10, kDot = 10, kRowSpace = 14;

void fill(HDC dc, const RECT &r, COLORREF colour) {
    SetDCBrushColor(dc, colour);
    FillRect(dc, &r, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
}

int widthOf(HDC dc, const std::wstring &text) {
    SIZE size{};
    GetTextExtentPoint32W(dc, text.c_str(), static_cast<int>(text.size()), &size);
    return size.cx;
}

void words(HDC dc, const std::wstring &text, RECT room, COLORREF colour) {
    if (room.right <= room.left) return;
    SetTextColor(dc, colour);
    DrawTextW(dc, text.c_str(), static_cast<int>(text.size()), &room,
              DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
}

}  // namespace

PickerWindow::PickerWindow(HINSTANCE instance, bool simulated) : instance_(instance), simulated_(simulated) {
    WNDCLASSW kind{};
    kind.lpfnWndProc = proc;
    kind.hInstance = instance;
    kind.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    kind.lpszClassName = kClass;
    RegisterClassW(&kind);
}

void PickerWindow::show(const std::optional<PickerView> &view, const Looks &looks) {
    if (!view || view->rows.empty()) return close();
    std::vector<Row> rows;
    for (const SessionInfo &session : view->rows) {
        const auto look = looks.of(session.status);
        rows.push_back({picker_row(session, view->now),
                        look ? std::optional(RGB(look->r, look->g, look->b)) : std::nullopt});
    }
    if (window_ && rows == rows_ && view->chosen == chosen_) return;
    const bool resized = !window_ || rows.size() != rows_.size();
    rows_ = std::move(rows);
    chosen_ = view->chosen;
    if (!window_ && !open()) return;
    if (simulated_) {
        std::wstring text;
        for (size_t i = 0; i < rows_.size(); i++) {
            const auto &[tool, folder, state] = rows_[i].words;
            text += (i ? L"\n" : L"") + std::wstring(i == chosen_ ? L"> " : L"  ") + tool + L", " + folder + L", " +
                    state;
        }
        SetWindowTextW(window_, text.c_str());
    }
    if (resized) layOut();
    InvalidateRect(window_, nullptr, FALSE);
    UpdateWindow(window_);
}

// Made anew each time, on the screen that is in use: so it has that screen's scale and the colours now in force.
bool PickerWindow::open() {
    MONITORINFO monitor{};
    monitor.cbSize = sizeof monitor;
    GetMonitorInfoW(MonitorFromWindow(GetForegroundWindow(), MONITOR_DEFAULTTOPRIMARY), &monitor);
    const RECT &area = monitor.rcWork;
    window_ = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOPMOST | WS_EX_TOOLWINDOW, kClass, L"AI sessions", WS_POPUP,
                              (area.left + area.right) / 2, (area.top + area.bottom) / 2, 0, 0, nullptr, nullptr,
                              instance_, nullptr);
    if (!window_) return false;
    SetWindowLongPtrW(window_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
    followTheme(window_);
    dpi_ = GetDpiForWindow(window_);
    NONCLIENTMETRICSW metrics{};
    metrics.cbSize = sizeof metrics;
    if (SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof metrics, &metrics, 0, dpi_))
        font_ = CreateFontIndirectW(&metrics.lfMessageFont);
    return true;
}

void PickerWindow::close() {
    if (window_) DestroyWindow(std::exchange(window_, nullptr));
    if (font_) DeleteObject(std::exchange(font_, nullptr));
    rows_.clear();
}

void PickerWindow::layOut() {
    const HDC dc = GetDC(window_);
    const HGDIOBJ before = SelectObject(dc, font_ ? font_ : GetStockObject(DEFAULT_GUI_FONT));
    TEXTMETRICW text{};
    GetTextMetricsW(dc, &text);
    SelectObject(dc, before);
    ReleaseDC(window_, dc);
    rowHeight_ = static_cast<int>(text.tmHeight) + scaled(kRowSpace);
    MONITORINFO monitor{};
    monitor.cbSize = sizeof monitor;
    GetMonitorInfoW(MonitorFromWindow(window_, MONITOR_DEFAULTTONEAREST), &monitor);
    const RECT &area = monitor.rcWork;
    // As wide as the letters are large, since Windows can enlarge those by themselves.
    const int wide = std::min(std::max(scaled(kWidth), 60 * static_cast<int>(text.tmAveCharWidth)),
                              static_cast<int>(area.right - area.left) - 2 * scaled(kMargin));
    const int high = static_cast<int>(std::min(rows_.size(), kMostRows)) * rowHeight_ + 2 * scaled(kMargin);
    SetWindowPos(window_, HWND_TOPMOST, (area.left + area.right - wide) / 2, (area.top + area.bottom - high) / 2, wide,
                 high, SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

void PickerWindow::paint(HDC dc) const {
    const PictureColours colours = pictureColours();
    RECT all{};
    GetClientRect(window_, &all);
    fill(dc, all, colours.capEdge);
    InflateRect(&all, -1, -1);
    fill(dc, all, colours.cap);
    SelectObject(dc, font_ ? font_ : GetStockObject(DEFAULT_GUI_FONT));
    SetBkMode(dc, TRANSPARENT);
    const int margin = scaled(kMargin), gap = scaled(kGap), dot = scaled(kDot);
    const size_t first = picker_first(chosen_, kMostRows), end = std::min(rows_.size(), first + kMostRows);
    for (size_t i = first; i < end; i++) {
        const auto &[row, status] = rows_[i];
        const int top = margin + static_cast<int>(i - first) * rowHeight_;
        RECT room{all.left + margin, top, all.right - margin, top + rowHeight_};
        const bool chosen = i == chosen_;
        if (chosen) fill(dc, room, colours.marked);
        const COLORREF ink = chosen ? colours.markedText : colours.text;
        room.left += gap;
        room.right -= gap;
        if (status) {
            SelectObject(dc, GetStockObject(DC_PEN));
            SelectObject(dc, GetStockObject(DC_BRUSH));
            SetDCPenColor(dc, ink);
            SetDCBrushColor(dc, *status);
            const int from = top + (rowHeight_ - dot) / 2;
            Ellipse(dc, room.left, from, room.left + dot, from + dot);
        }
        room.left += dot + gap;
        // The state is always whole, then the folder has what the tool's name leaves.
        RECT state = room;
        state.left = std::max(room.left, room.right - widthOf(dc, row.state) - 1);
        words(dc, row.state, state, ink);
        room.right = state.left - gap;
        RECT tool = room;
        tool.right = std::min(room.left + widthOf(dc, row.tool) + 1, room.left + (room.right - room.left) / 2);
        words(dc, row.tool, tool, ink);
        room.left = tool.right + gap;
        words(dc, row.folder, room, ink);
    }
}

LRESULT CALLBACK PickerWindow::proc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    const auto *self = reinterpret_cast<const PickerWindow *>(GetWindowLongPtrW(window, GWLP_USERDATA));
    switch (message) {
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;
        case WM_ERASEBKGND:
            return TRUE;  // all of it is painted at once, or it would flicker
        case WM_PAINT: {
            PAINTSTRUCT paint;
            const HDC dc = BeginPaint(window, &paint);
            RECT all{};
            GetClientRect(window, &all);
            const HDC buffer = CreateCompatibleDC(dc);
            const HBITMAP image = CreateCompatibleBitmap(dc, all.right, all.bottom);
            if (self && buffer && image) {
                const int before = SaveDC(buffer);
                SelectObject(buffer, image);
                self->paint(buffer);
                BitBlt(dc, 0, 0, all.right, all.bottom, buffer, 0, 0, SRCCOPY);
                RestoreDC(buffer, before);
            }
            if (image) DeleteObject(image);
            if (buffer) DeleteDC(buffer);
            EndPaint(window, &paint);
            return 0;
        }
    }
    if (const auto result = themeMessage(window, message, wParam, lParam)) return *result;
    return DefWindowProcW(window, message, wParam, lParam);
}

}  // namespace tl
