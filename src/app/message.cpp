#include "app/message.h"

#include <commctrl.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>

#include "app/resource.h"
#include "app/theme.h"

namespace tl {
namespace {

constexpr UINT kScaled = WM_APP + 24;  // to itself: its scale has changed
constexpr INT_PTR kOther = 2;          // what the dialog ends with if the second button was chosen
constexpr int kPoints = 9;             // the size of the dialog's own font
// In dialog units, for a font of that size.
constexpr int kMargin = 8, kWidest = 230, kNarrowest = 90, kButtonWidth = 50, kButtonHeight = 14, kFoot = 26;

struct Message {
    const std::wstring &text;
    UINT kind;
    const std::wstring &other;
    HICON icon = nullptr;
    HFONT font = nullptr;
    int foot = 0;  // where the lower part begins, in pixels
};

// Gives the dialog Windows' font for messages, which is as large as the user has asked for in Windows.
void setFont(HWND dialog, Message &message, UINT dpi) {
    NONCLIENTMETRICSW metrics{};
    metrics.cbSize = sizeof metrics;
    if (!SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof metrics, &metrics, 0, dpi)) return;
    const HFONT font = CreateFontIndirectW(&metrics.lfMessageFont);
    if (!font) return;
    for (const int id : {IDC_MESSAGETEXT, IDC_MESSAGEOTHER, IDOK})
        SendDlgItemMessageW(dialog, id, WM_SETFONT, reinterpret_cast<WPARAM>(font), 0);
    if (message.font) DeleteObject(message.font);
    message.font = font;
}

// Makes the dialog as large as the text needs.
void layOut(HWND dialog, Message &message) {
    const auto item = [dialog](int id) { return GetDlgItem(dialog, id); };
    RECT margin{kMargin, kFoot, 0, 0}, widths{kNarrowest, 0, kWidest, 0}, button{0, 0, kButtonWidth, kButtonHeight};
    const UINT dpi = GetDpiForWindow(dialog);
    setFont(dialog, message, dpi);
    const HFONT letters = reinterpret_cast<HFONT>(SendMessageW(item(IDC_MESSAGETEXT), WM_GETFONT, 0, 0));
    const int usual = MulDiv(kPoints, static_cast<int>(dpi), 72);
    LOGFONTW font{};
    GetObjectW(letters, sizeof font, &font);
    const int now = font.lfHeight ? std::abs(font.lfHeight) : usual;
    for (RECT *r : {&margin, &widths, &button}) {
        MapDialogRect(dialog, r);
        for (LONG *side : {&r->left, &r->top, &r->right, &r->bottom}) *side = MulDiv(*side, now, usual);
    }
    const int gap = margin.left, size = GetSystemMetricsForDpi(SM_CXICON, dpi);
    const HICON old = message.icon;
    message.icon = nullptr;
    LoadIconWithScaleDown(nullptr, message.kind == MB_ICONWARNING ? IDI_WARNING : IDI_INFORMATION, size, size,
                          &message.icon);
    SendMessageW(item(IDC_MESSAGEICON), STM_SETICON, reinterpret_cast<WPARAM>(message.icon), 0);
    if (old) DestroyIcon(old);

    RECT text{0, 0, widths.right, 0};
    const HDC dc = GetDC(dialog);
    const HGDIOBJ before = SelectObject(dc, letters);
    DrawTextW(dc, message.text.c_str(), -1, &text, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX | DT_EDITCONTROL);
    SIZE words{};
    GetTextExtentPoint32W(dc, message.other.c_str(), static_cast<int>(message.other.size()), &words);
    SelectObject(dc, before);
    ReleaseDC(dialog, dc);
    const int left = 2 * gap + size, high = std::max(size, static_cast<int>(text.bottom));
    // The second button is wider than OK if its words are.
    const int other = message.other.empty() ? 0 : std::max<int>(button.right, words.cx + 2 * gap);
    const int buttons = other ? other + button.right + 3 * gap : 0;
    const int width = std::max(left + static_cast<int>(std::max(widths.left, text.right)) + 2 * gap, buttons);
    message.foot = high + 4 * gap;
    const auto place = [&](int id, int x, int y, int w, int h) {
        SetWindowPos(item(id), nullptr, x, y, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
    };
    place(IDC_MESSAGEICON, gap, 2 * gap + (high - size) / 2, size, size);
    place(IDC_MESSAGETEXT, left, 2 * gap + (high - text.bottom) / 2, width - left - gap, text.bottom);
    const int down = message.foot + (margin.top - button.bottom) / 2, ok = width - gap - button.right;
    place(IDOK, ok, down, button.right, button.bottom);
    place(IDC_MESSAGEOTHER, ok - gap - other, down, other, button.bottom);

    RECT window{}, inside{};
    GetWindowRect(dialog, &window);
    GetClientRect(dialog, &inside);
    const int w = window.right - window.left - inside.right + width;
    const int h = window.bottom - window.top - inside.bottom + message.foot + margin.top;
    SetWindowPos(dialog, nullptr, 0, 0, w, h, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    InvalidateRect(dialog, nullptr, TRUE);
}

// Puts it in the middle of the screen its owner is on. It may reach over to the next one itself, once it has grown.
void centre(HWND dialog) {
    RECT window{};
    GetWindowRect(dialog, &window);
    MONITORINFO monitor{sizeof monitor, {}, {}, 0};
    GetMonitorInfoW(MonitorFromWindow(GetWindow(dialog, GW_OWNER), MONITOR_DEFAULTTONEAREST), &monitor);
    const RECT &area = monitor.rcWork;
    SetWindowPos(dialog, nullptr, (area.left + area.right - (window.right - window.left)) / 2,
                 (area.top + area.bottom - (window.bottom - window.top)) / 2, 0, 0,
                 SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

// Ctrl+C copies a message, as it does in Windows' own.
void copy(HWND dialog, const Message &message) {
    const std::wstring line = L"---------------------------\r\n";
    const std::wstring buttons = (message.other.empty() ? L"" : message.other + L"   ") + L"OK   \r\n";
    const std::wstring all = line + L"Tapalight\r\n" + line + message.text + L"\r\n" + line + buttons + line;
    const size_t bytes = (all.size() + 1) * sizeof(wchar_t);
    const HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (!memory) return;
    if (void *to = GlobalLock(memory)) {
        std::memcpy(to, all.c_str(), bytes);
        GlobalUnlock(memory);
        if (OpenClipboard(dialog)) {
            EmptyClipboard();
            const bool taken = SetClipboardData(CF_UNICODETEXT, memory) != nullptr;
            CloseClipboard();
            if (taken) return;
        }
    }
    GlobalFree(memory);
}

LRESULT CALLBACK keys(HWND button, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR id, DWORD_PTR data) {
    if (message == WM_NCDESTROY) RemoveWindowSubclass(button, keys, id);
    if (message == WM_KEYDOWN && wParam == 'C' && GetKeyState(VK_CONTROL) < 0) {
        copy(GetParent(button), *reinterpret_cast<const Message *>(data));
        return 0;
    }
    return DefSubclassProc(button, message, wParam, lParam);
}

INT_PTR CALLBACK proc(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_INITDIALOG) SetWindowLongPtrW(dialog, DWLP_USER, lParam);
    auto *shown = reinterpret_cast<Message *>(GetWindowLongPtrW(dialog, DWLP_USER));
    if (!shown) return FALSE;
    switch (message) {
        case WM_INITDIALOG:
            SetDlgItemTextW(dialog, IDC_MESSAGETEXT, shown->text.c_str());
            SetDlgItemTextW(dialog, IDC_MESSAGEOTHER, shown->other.c_str());
            for (const int id : {IDC_MESSAGEOTHER, IDOK})
                SetWindowSubclass(GetDlgItem(dialog, id), keys, 0, static_cast<DWORD_PTR>(lParam));
            if (!shown->other.empty()) ShowWindow(GetDlgItem(dialog, IDC_MESSAGEOTHER), SW_SHOWNA);
            layOut(dialog, *shown);
            centre(dialog);
            followTheme(dialog);
            MessageBeep(shown->kind);
            SetFocus(GetDlgItem(dialog, IDOK));  // not the other button, though it comes first: Enter does no more
            return FALSE;
        case WM_DPICHANGED:
            PostMessageW(dialog, kScaled, 0, 0);
            return FALSE;  // the dialog still has to scale itself
        case kScaled:
            layOut(dialog, *shown);
            return TRUE;
        case WM_COMMAND:
            if (LOWORD(wParam) == IDCANCEL || LOWORD(wParam) == IDOK) EndDialog(dialog, 0);
            if (LOWORD(wParam) == IDC_MESSAGEOTHER) EndDialog(dialog, kOther);
            return TRUE;
        case WM_CTLCOLORSTATIC:
            return reinterpret_cast<INT_PTR>(messageColours(reinterpret_cast<HDC>(wParam)));
        case WM_ERASEBKGND: {
            const HDC dc = reinterpret_cast<HDC>(wParam);
            RECT upper{}, lower{};
            GetClientRect(dialog, &upper);
            lower = upper;
            upper.bottom = lower.top = shown->foot;
            FillRect(dc, &upper, messageColours(dc));
            FillRect(dc, &lower, reinterpret_cast<HBRUSH>(SendMessageW(dialog, WM_CTLCOLORDLG, wParam,
                                                                       reinterpret_cast<LPARAM>(dialog))));
            SetWindowLongPtrW(dialog, DWLP_MSGRESULT, TRUE);
            return TRUE;
        }
    }
    return themeDialogMessage(dialog, message, wParam, lParam);
}

}  // namespace

bool showMessage(HINSTANCE instance, HWND owner, const std::wstring &text, UINT kind, const std::wstring &other) {
    Message message{text, kind, other};
    const INT_PTR end =
        DialogBoxParamW(instance, MAKEINTRESOURCEW(IDD_MESSAGE), owner, proc, reinterpret_cast<LPARAM>(&message));
    if (message.icon) DestroyIcon(message.icon);
    if (message.font) DeleteObject(message.font);
    return end == kOther;
}

}  // namespace tl
