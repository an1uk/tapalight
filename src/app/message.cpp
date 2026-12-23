#include "app/message.h"

#include <commctrl.h>

#include <algorithm>
#include <cstring>

#include "app/resource.h"
#include "app/theme.h"

namespace tl {
namespace {

constexpr UINT kScaled = WM_APP + 24;  // to itself: its scale has changed
// In dialog units.
constexpr int kMargin = 8, kWidest = 230, kNarrowest = 90, kButtonWidth = 50, kButtonHeight = 14, kFoot = 26;

struct Message {
    const std::wstring &text;
    UINT kind;
    HICON icon = nullptr;
    int foot = 0;  // where the lower part begins, in pixels
};

// Makes the dialog as large as the text needs, in the middle of the screen its owner is on.
void layOut(HWND dialog, Message &message) {
    const auto item = [dialog](int id) { return GetDlgItem(dialog, id); };
    RECT margin{kMargin, kFoot, 0, 0}, widths{kNarrowest, 0, kWidest, 0}, button{0, 0, kButtonWidth, kButtonHeight};
    for (RECT *r : {&margin, &widths, &button}) MapDialogRect(dialog, r);
    const int gap = margin.left, size = GetSystemMetricsForDpi(SM_CXICON, GetDpiForWindow(dialog));
    const HICON old = message.icon;
    message.icon = nullptr;
    LoadIconWithScaleDown(nullptr, message.kind == MB_ICONWARNING ? IDI_WARNING : IDI_INFORMATION, size, size,
                          &message.icon);
    SendMessageW(item(IDC_MESSAGEICON), STM_SETICON, reinterpret_cast<WPARAM>(message.icon), 0);
    if (old) DestroyIcon(old);

    RECT text{0, 0, widths.right, 0};
    const HDC dc = GetDC(dialog);
    const HGDIOBJ font = SelectObject(dc, reinterpret_cast<HFONT>(SendMessageW(dialog, WM_GETFONT, 0, 0)));
    DrawTextW(dc, message.text.c_str(), -1, &text, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX | DT_EDITCONTROL);
    SelectObject(dc, font);
    ReleaseDC(dialog, dc);
    const int left = 2 * gap + size, high = std::max(size, static_cast<int>(text.bottom));
    const int width = left + std::max(widths.left, text.right) + 2 * gap;
    message.foot = high + 4 * gap;
    const auto place = [&](int id, int x, int y, int w, int h) {
        SetWindowPos(item(id), nullptr, x, y, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
    };
    place(IDC_MESSAGEICON, gap, 2 * gap + (high - size) / 2, size, size);
    place(IDC_MESSAGETEXT, left, 2 * gap + (high - text.bottom) / 2, width - left - gap, text.bottom);
    place(IDOK, width - gap - button.right, message.foot + (margin.top - button.bottom) / 2, button.right,
          button.bottom);

    RECT window{}, inside{};
    GetWindowRect(dialog, &window);
    GetClientRect(dialog, &inside);
    const int w = window.right - window.left - inside.right + width;
    const int h = window.bottom - window.top - inside.bottom + message.foot + margin.top;
    MONITORINFO monitor{sizeof monitor, {}, {}, 0};
    GetMonitorInfoW(MonitorFromWindow(dialog, MONITOR_DEFAULTTONEAREST), &monitor);
    const RECT &area = monitor.rcWork;
    SetWindowPos(dialog, nullptr, (area.left + area.right - w) / 2, (area.top + area.bottom - h) / 2, w, h,
                 SWP_NOZORDER | SWP_NOACTIVATE);
    InvalidateRect(dialog, nullptr, TRUE);
}

// Ctrl+C copies a message, as it does in Windows' own.
void copy(HWND dialog, const std::wstring &text) {
    const std::wstring line = L"---------------------------\r\n";
    const std::wstring all = line + L"Tapalight\r\n" + line + text + L"\r\n" + line + L"OK   \r\n" + line;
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
        copy(GetParent(button), reinterpret_cast<const Message *>(data)->text);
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
            SetWindowSubclass(GetDlgItem(dialog, IDOK), keys, 0, lParam);
            layOut(dialog, *shown);
            followTheme(dialog);
            MessageBeep(shown->kind);
            return TRUE;
        case WM_DPICHANGED:
            PostMessageW(dialog, kScaled, 0, 0);
            return FALSE;  // the dialog still has to scale itself
        case kScaled:
            layOut(dialog, *shown);
            return TRUE;
        case WM_COMMAND:
            if (LOWORD(wParam) == IDCANCEL || LOWORD(wParam) == IDOK) EndDialog(dialog, 0);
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

void showMessage(HINSTANCE instance, HWND owner, const std::wstring &text, UINT kind) {
    Message message{text, kind};
    DialogBoxParamW(instance, MAKEINTRESOURCEW(IDD_MESSAGE), owner, proc, reinterpret_cast<LPARAM>(&message));
    if (message.icon) DestroyIcon(message.icon);
}

}  // namespace tl
