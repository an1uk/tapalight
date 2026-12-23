#include "app/about.h"

#include <commctrl.h>

#include "app/message.h"
#include "app/resource.h"
#include "app/theme.h"
#include "app/version.h"
#include "core/text.h"

namespace tl {
namespace {

constexpr UINT kScaled = WM_APP + 23;  // to itself: its scale has changed

struct About {
    HINSTANCE instance;
    const std::function<bool(const std::string &)> &open;
    HICON icon = nullptr;
};

void loadIcon(HWND dialog, About &about) {
    const HWND picture = GetDlgItem(dialog, IDC_ABOUTICON);
    RECT r{};
    GetClientRect(picture, &r);
    const HICON old = about.icon;
    about.icon = static_cast<HICON>(
        LoadImageW(about.instance, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON, r.bottom, r.bottom, LR_DEFAULTCOLOR));
    SendMessageW(picture, STM_SETICON, reinterpret_cast<WPARAM>(about.icon), 0);
    if (old) DestroyIcon(old);
}

INT_PTR CALLBACK proc(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_INITDIALOG) SetWindowLongPtrW(dialog, DWLP_USER, lParam);
    auto *about = reinterpret_cast<About *>(GetWindowLongPtrW(dialog, DWLP_USER));
    if (!about) return FALSE;
    switch (message) {
        case WM_INITDIALOG:
            loadIcon(dialog, *about);
            SetDlgItemTextW(dialog, IDC_ABOUTNAME, L"Tapalight " TL_VERSION);
            followTheme(dialog);
            return TRUE;
        case WM_DPICHANGED:
            PostMessageW(dialog, kScaled, 0, 0);
            return FALSE;  // the dialog still has to scale itself
        case kScaled:
            loadIcon(dialog, *about);
            return TRUE;
        case WM_COMMAND:
            if (LOWORD(wParam) == IDCANCEL || LOWORD(wParam) == IDOK) EndDialog(dialog, 0);
            return TRUE;
        case WM_NOTIFY: {
            const auto &note = *reinterpret_cast<const NMHDR *>(lParam);
            if (note.code != static_cast<UINT>(NM_CLICK) && note.code != static_cast<UINT>(NM_RETURN)) break;
            const std::string link = note.idFrom == IDC_SOURCE    ? TL_SOURCE_LINK
                                     : note.idFrom == IDC_SUPPORT ? TL_SUPPORT_LINK
                                                                  : "";
            if (!link.empty() && !about->open(link))
                showMessage(about->instance, dialog, L"This could not be opened: " + wide(link), MB_ICONWARNING);
            return TRUE;
        }
    }
    return themeDialogMessage(dialog, message, wParam, lParam);
}

}  // namespace

void showAbout(HINSTANCE instance, HWND owner, const std::function<bool(const std::string &)> &open) {
    const INITCOMMONCONTROLSEX links{sizeof links, ICC_LINK_CLASS};
    InitCommonControlsEx(&links);
    About about{instance, open};
    DialogBoxParamW(instance, MAKEINTRESOURCEW(IDD_ABOUT), owner, proc, reinterpret_cast<LPARAM>(&about));
    if (about.icon) DestroyIcon(about.icon);
}

}  // namespace tl
