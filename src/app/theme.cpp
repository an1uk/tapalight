#include "app/theme.h"

#include <commctrl.h>
#include <dwmapi.h>
#include <uxtheme.h>
#include <vsstyle.h>

#include <algorithm>
#include <iterator>
#include <string_view>
#include <utility>

namespace tl {
namespace {

// Windows 10 2004. The two unnamed functions are as they are used here since 18362, but the title bar's attribute is
// not, and the tray menu could not know that before a window has opened.
constexpr DWORD kFirstBuild = 19041;
constexpr const wchar_t *kFollows = L"Tapalight.Theme";     // a property of the windows that follow the theme
constexpr const wchar_t *kLater = L"Tapalight.ThemeLater";  // of an open list that is to get its style

// Found while the program runs, as not every Windows has all of it, and only when a window is to be dark.
struct Offered {
    decltype(&::SetWindowTheme) setWindowTheme = nullptr;
    decltype(&::GetWindowTheme) getWindowTheme = nullptr;
    decltype(&::DrawThemeBackground) drawThemeBackground = nullptr;
    decltype(&::GetThemePartSize) getThemePartSize = nullptr;
    decltype(&::IsThemeActive) isThemeActive = nullptr;
    decltype(&::DwmSetWindowAttribute) setWindowAttribute = nullptr;
    int(WINAPI *setAppMode)(int) = nullptr;  // for menus and Windows' own dialogs: 0 as ever, 2 dark
    void(WINAPI *flushMenus)() = nullptr;
    bool all = true;

    Offered() {
        OSVERSIONINFOEXW least{};
        least.dwOSVersionInfoSize = sizeof least;
        least.dwMajorVersion = 10;
        least.dwBuildNumber = kFirstBuild;
        const DWORDLONG atLeast = VerSetConditionMask(VerSetConditionMask(0, VER_MAJORVERSION, VER_GREATER_EQUAL),
                                                      VER_BUILDNUMBER, VER_GREATER_EQUAL);
        all = VerifyVersionInfoW(&least, VER_MAJORVERSION | VER_BUILDNUMBER, atLeast);
        if (!all) return;
        const HMODULE styles = LoadLibraryExW(L"uxtheme.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        const HMODULE frames = LoadLibraryExW(L"dwmapi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        find(setWindowTheme, styles, "SetWindowTheme");
        find(getWindowTheme, styles, "GetWindowTheme");
        find(drawThemeBackground, styles, "DrawThemeBackground");
        find(getThemePartSize, styles, "GetThemePartSize");
        find(isThemeActive, styles, "IsThemeActive");
        find(setAppMode, styles, MAKEINTRESOURCEA(135));
        find(flushMenus, styles, MAKEINTRESOURCEA(136));
        find(setWindowAttribute, frames, "DwmSetWindowAttribute");
    }

    template <typename Function>
    void find(Function &function, HMODULE library, const char *name) {
        function = library ? reinterpret_cast<Function>(reinterpret_cast<void *>(GetProcAddress(library, name)))
                           : nullptr;
        all = all && function;
    }
};

const Offered &offered() {
    static const Offered found;
    return found;
}

ThemeSetting settingOfWindows() {
    DWORD light = 1, size = sizeof light;
    const bool known = RegGetValueW(HKEY_CURRENT_USER,
                                    L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                                    L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &size) == ERROR_SUCCESS;
    HIGHCONTRASTW contrast{};
    contrast.cbSize = sizeof contrast;
    SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof contrast, &contrast, 0);
    return {known && !light, (contrast.dwFlags & HCF_HIGHCONTRASTON) != 0};
}

std::function<ThemeSetting()> setting = settingOfWindows;
bool dark = false;     // what the windows are now
bool refused = false;  // Windows would not make a title bar dark

// Kept for good: a control may still be drawing with one when the theme changes.
HBRUSH brush(COLORREF colour) {
    static const HBRUSH back = CreateSolidBrush(kDark.back), field = CreateSolidBrush(kDark.field),
                        marked = CreateSolidBrush(kDark.marked);
    return colour == kDark.field ? field : colour == kDark.marked ? marked : back;
}

HBRUSH colours(HDC dc, COLORREF text, COLORREF back) {
    SetTextColor(dc, text);
    SetBkColor(dc, back);
    return brush(back);
}

void fill(HDC dc, const RECT &r, COLORREF colour) {
    SetDCBrushColor(dc, colour);
    FillRect(dc, &r, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
}

void frame(HDC dc, RECT r, COLORREF colour, int width = 1) {
    SetDCBrushColor(dc, colour);
    for (; width > 0; width--) {
        FrameRect(dc, &r, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
        InflateRect(&r, -1, -1);
    }
}

void focusMark(HDC dc, const RECT &r) { frame(dc, r, kDark.focus, GetSystemMetrics(SM_CXFOCUSBORDER)); }

bool isClass(HWND window, std::wstring_view name) {
    wchar_t kind[64];
    const int length = GetClassNameW(window, kind, static_cast<int>(std::size(kind)));
    return CompareStringOrdinal(kind, length, name.data(), static_cast<int>(name.size()), TRUE) == CSTR_EQUAL;
}

// What the keyboard has shown so far: the focus, and the letters to press with Alt.
bool hidden(HWND control, int what) { return (SendMessageW(control, WM_QUERYUISTATE, 0, 0) & what) != 0; }

// Returns where the text is.
RECT drawText(HDC dc, HWND control, RECT r, COLORREF colour, UINT format) {
    wchar_t text[256] = L"";
    GetWindowTextW(control, text, static_cast<int>(std::size(text)));
    const HGDIOBJ font = SelectObject(dc, reinterpret_cast<HFONT>(SendMessageW(control, WM_GETFONT, 0, 0)));
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, colour);
    format |= DT_SINGLELINE | (hidden(control, UISF_HIDEACCEL) ? DT_HIDEPREFIX : 0);
    DrawTextW(dc, text, -1, &r, format | DT_VCENTER);
    RECT size{};
    const int height = DrawTextW(dc, text, -1, &size, format | DT_CALCRECT);
    SelectObject(dc, font);
    r.top = (r.top + r.bottom - height) / 2;
    return {r.left, r.top, std::min(r.right, r.left + size.right), r.top + height};
}

// A check box or a radio button. A radio button has no style at all while it is dark (GetWindowTheme gives nothing
// for it), so its mark is drawn here: a ring, filled and with a dot in it when it is the one chosen.
void drawCheckBox(const NMCUSTOMDRAW &item, bool disabled, bool radio) {
    const HWND box = item.hdr.hwndFrom;
    const HDC dc = item.hdc;
    RECT r = item.rc;
    fill(dc, r, kDark.back);
    const HTHEME style = offered().getWindowTheme(box);
    const int first = SendMessageW(box, BM_GETCHECK, 0, 0) == BST_CHECKED ? CBS_CHECKEDNORMAL : CBS_UNCHECKEDNORMAL;
    const int state = first + (disabled                          ? CBS_UNCHECKEDDISABLED - CBS_UNCHECKEDNORMAL
                               : item.uItemState & CDIS_SELECTED ? CBS_UNCHECKEDPRESSED - CBS_UNCHECKEDNORMAL
                               : item.uItemState & CDIS_HOT      ? CBS_UNCHECKEDHOT - CBS_UNCHECKEDNORMAL
                                                                 : 0);
    SIZE size{};
    if (radio) size.cx = size.cy = MulDiv(13, static_cast<int>(GetDpiForWindow(box)), 96);  // as Windows' own
    else offered().getThemePartSize(style, dc, BP_CHECKBOX, state, nullptr, TS_DRAW, &size);
    RECT mark{r.left, (r.top + r.bottom - size.cy) / 2, r.left + size.cx, 0};
    mark.bottom = mark.top + size.cy;
    if (radio) {
        const bool chosen = first == CBS_CHECKEDNORMAL;
        const HGDIOBJ pen = SelectObject(dc, GetStockObject(DC_PEN)), brush = SelectObject(dc, GetStockObject(DC_BRUSH));
        SetDCPenColor(dc, disabled ? kDark.disabledEdge : chosen ? kDark.accent : kDark.edge);
        SetDCBrushColor(dc, chosen && !disabled ? kDark.accent : item.uItemState & CDIS_HOT ? kDark.hot : kDark.field);
        Ellipse(dc, mark.left, mark.top, mark.right, mark.bottom);
        if (chosen) {
            const int in = std::max(2L, size.cx * 5 / 16);
            SetDCPenColor(dc, kDark.back);
            SetDCBrushColor(dc, kDark.back);
            Ellipse(dc, mark.left + in, mark.top + in, mark.right - in, mark.bottom - in);
        }
        SelectObject(dc, pen);
        SelectObject(dc, brush);
    } else {
        offered().drawThemeBackground(style, dc, BP_CHECKBOX, state, &mark, nullptr);
        if (disabled) frame(dc, mark, kDark.disabledEdge);  // Windows' own can hardly be seen
    }
    r.left = mark.right + size.cx / 4;
    RECT text = drawText(dc, box, r, disabled ? kDark.disabled : kDark.text, DT_LEFT);
    if (item.uItemState & CDIS_FOCUS && !hidden(box, UISF_HIDEFOCUS)) {
        InflateRect(&text, 2, 1);
        focusMark(dc, text);
    }
}

LRESULT drawButton(const NMCUSTOMDRAW &item) {
    if (item.dwDrawStage != CDDS_PREPAINT) return CDRF_DODEFAULT;
    const HWND button = item.hdr.hwndFrom;
    const bool disabled = !IsWindowEnabled(button);
    const LONG_PTR kind = GetWindowLongPtrW(button, GWL_STYLE) & BS_TYPEMASK;
    if (kind == BS_AUTOCHECKBOX || kind == BS_AUTORADIOBUTTON) {
        drawCheckBox(item, disabled, kind == BS_AUTORADIOBUTTON);
        return CDRF_SKIPDEFAULT;
    }
    if (kind != BS_PUSHBUTTON && kind != BS_DEFPUSHBUTTON) return CDRF_DODEFAULT;
    const HDC dc = item.hdc;
    RECT r = item.rc;
    fill(dc, r, kDark.back);
    InflateRect(&r, -1, -1);  // as large as it is in light
    fill(dc, r, disabled                          ? kDark.button
                : item.uItemState & CDIS_SELECTED ? kDark.pressed
                : item.uItemState & CDIS_HOT      ? kDark.hot
                                                  : kDark.button);
    frame(dc, r, disabled ? kDark.disabledEdge : kind == BS_DEFPUSHBUTTON ? kDark.focus : kDark.edge);
    drawText(dc, button, r, disabled ? kDark.disabled : kDark.text, DT_CENTER);
    if (item.uItemState & CDIS_FOCUS && !hidden(button, UISF_HIDEFOCUS)) {
        InflateRect(&r, -2, -2);
        focusMark(dc, r);
    }
    return CDRF_SKIPDEFAULT;
}

void drawTabs(HWND tabs, HDC dc) {
    RECT all{};
    GetClientRect(tabs, &all);
    fill(dc, all, kDark.back);
    const HGDIOBJ font = SelectObject(dc, reinterpret_cast<HFONT>(SendMessageW(tabs, WM_GETFONT, 0, 0)));
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, kDark.text);
    TCHITTESTINFO mouse{};
    GetCursorPos(&mouse.pt);
    ScreenToClient(tabs, &mouse.pt);
    const int hot = TabCtrl_HitTest(tabs, &mouse), front = TabCtrl_GetCurSel(tabs);
    for (int i = 0; i < TabCtrl_GetItemCount(tabs); i++) {
        RECT r{};
        wchar_t text[64] = L"";
        TCITEMW tab{};
        tab.mask = TCIF_TEXT;
        tab.pszText = text;
        tab.cchTextMax = static_cast<int>(std::size(text));
        TabCtrl_GetItemRect(tabs, i, &r);
        TabCtrl_GetItem(tabs, i, &tab);
        r.bottom = std::min(r.bottom, all.bottom);
        fill(dc, r, i == front ? kDark.button : i == hot ? kDark.hot : kDark.back);
        frame(dc, r, kDark.edge);
        const LONG line = std::max(2L, (r.bottom - r.top) / 10);
        if (i == front) fill(dc, {r.left, r.bottom - line, r.right, r.bottom}, kDark.accent);
        DrawTextW(dc, text, -1, &r, DT_CENTER | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
        if (i == front && GetFocus() == tabs && !hidden(tabs, UISF_HIDEFOCUS)) {
            InflateRect(&r, -3, -3);
            focusMark(dc, r);
        }
    }
    SelectObject(dc, font);
}

LRESULT CALLBACK tabsProc(HWND tabs, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR id, DWORD_PTR) {
    if (message == WM_NCDESTROY) RemoveWindowSubclass(tabs, tabsProc, id);
    if (dark && message == WM_ERASEBKGND) return TRUE;
    if (dark && message == WM_PAINT) {
        PAINTSTRUCT paint{};
        if (const HDC dc = BeginPaint(tabs, &paint)) drawTabs(tabs, dc);
        EndPaint(tabs, &paint);
        return 0;
    }
    const LRESULT result = DefSubclassProc(tabs, message, wParam, lParam);
    if (dark && (message == WM_SETFOCUS || message == WM_KILLFOCUS || message == WM_UPDATEUISTATE))
        InvalidateRect(tabs, nullptr, FALSE);
    return result;
}

// A box with a scroll bar: the style that makes the bar dark has a light edge for the box.
LRESULT CALLBACK scrolledProc(HWND box, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR id, DWORD_PTR) {
    if (message == WM_NCDESTROY) RemoveWindowSubclass(box, scrolledProc, id);
    const LRESULT result = DefSubclassProc(box, message, wParam, lParam);
    if (dark && message == WM_NCPAINT) {
        if (const HDC dc = GetWindowDC(box)) {
            RECT r{};
            GetWindowRect(box, &r);
            OffsetRect(&r, -r.left, -r.top);
            frame(dc, r, kDark.back, GetSystemMetricsForDpi(SM_CXEDGE, GetDpiForWindow(box)));
            frame(dc, r, GetFocus() == box ? kDark.focus : kDark.edge);
            ReleaseDC(box, dc);
        }
    }
    if (dark && (message == WM_SETFOCUS || message == WM_KILLFOCUS))
        RedrawWindow(box, nullptr, nullptr, RDW_INVALIDATE | RDW_FRAME);
    return result;
}

// A drop-down list. Giving it another style closes it, so one that is open gets it once it has closed.
LRESULT CALLBACK listProc(HWND list, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR id, DWORD_PTR) {
    if (message == WM_NCDESTROY) RemoveWindowSubclass(list, listProc, id);
    const LRESULT result = DefSubclassProc(list, message, wParam, lParam);
    if (message != CB_GETDROPPEDSTATE && GetPropW(list, kLater) && !SendMessageW(list, CB_GETDROPPEDSTATE, 0, 0)) {
        RemovePropW(list, kLater);
        offered().setWindowTheme(list, dark ? L"DarkMode_CFD" : nullptr, nullptr);
    }
    return result;
}

BOOL CALLBACK dressControl(HWND control, LPARAM) {
    if (isClass(control, WC_TABCONTROLW)) {
        SetWindowSubclass(control, tabsProc, 0, 0);
        return TRUE;
    }
    const bool list = isClass(control, WC_COMBOBOXW), edit = isClass(control, WC_EDITW);
    const bool scrolled = edit && GetWindowLongPtrW(control, GWL_STYLE) & WS_VSCROLL;
    const wchar_t *style = !dark ? nullptr : list || (edit && !scrolled) ? L"DarkMode_CFD" : L"DarkMode_Explorer";
    if (scrolled) SetWindowSubclass(control, scrolledProc, 0, 0);
    if (list) SetWindowSubclass(control, listProc, 0, 0);
    if (list && SendMessageW(control, CB_GETDROPPEDSTATE, 0, 0))
        SetPropW(control, kLater, reinterpret_cast<HANDLE>(1));
    else
        offered().setWindowTheme(control, style, nullptr);
    if (list) {
        COMBOBOXINFO parts{};
        parts.cbSize = sizeof parts;
        if (GetComboBoxInfo(control, &parts) && parts.hwndList) {
            offered().setWindowTheme(parts.hwndList, dark ? L"DarkMode_Explorer" : nullptr, nullptr);
            RedrawWindow(parts.hwndList, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME);
        }
    } else if (isClass(control, WC_LINK)) {
        LITEM item{};
        item.mask = LIF_ITEMINDEX | LIF_STATE;
        item.stateMask = LIS_DEFAULTCOLORS;  // the colour that WM_CTLCOLORSTATIC sets, not the system's
        item.state = dark ? LIS_DEFAULTCOLORS : 0;
        SendMessageW(control, LM_SETITEM, 0, reinterpret_cast<LPARAM>(&item));
    }
    return TRUE;
}

// Makes a window what dark says.
void dress(HWND window) {
    const BOOL title = dark;
    if (FAILED(offered().setWindowAttribute(window, DWMWA_USE_IMMERSIVE_DARK_MODE, &title, sizeof title)) && dark)
        refused = true;
    EnumChildWindows(window, dressControl, 0);
    RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
}

BOOL CALLBACK dressIfFollowing(HWND window, LPARAM) {
    if (GetPropW(window, kFollows)) dress(window);
    return TRUE;
}

}  // namespace

void readThemeFrom(std::function<ThemeSetting()> source) { setting = std::move(source); }

void refreshTheme() {
    ThemeSetting now = setting();
    now.able = now.able && !refused && (!drawnDark(now) || (offered().all && offered().isThemeActive()));
    if (drawnDark(now) == dark) return;
    dark = !dark;
    offered().setAppMode(dark ? 2 : 0);
    offered().flushMenus();
    EnumThreadWindows(GetCurrentThreadId(), dressIfFollowing, 0);
    if (dark && refused) refreshTheme();  // all light then, not half dark
}

void followTheme(HWND window) {
    refreshTheme();
    SetPropW(window, kFollows, reinterpret_cast<HANDLE>(1));
    if (dark) dress(window);
    if (dark && refused) refreshTheme();
}

std::optional<LRESULT> themeMessage(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    const auto result = [](HBRUSH brush) { return reinterpret_cast<LRESULT>(brush); };
    const HDC dc = reinterpret_cast<HDC>(wParam);
    const HWND control = reinterpret_cast<HWND>(lParam);
    switch (message) {
        case WM_SETTINGCHANGE:
            if (wParam == SPI_SETHIGHCONTRAST ||
                (lParam && std::wstring_view(reinterpret_cast<const wchar_t *>(lParam)) == L"ImmersiveColorSet"))
                refreshTheme();
            return std::nullopt;
        case WM_THEMECHANGED:
            refreshTheme();
            return std::nullopt;
    }
    if (!dark) return std::nullopt;
    switch (message) {
        case WM_ERASEBKGND: {
            RECT all{};
            GetClientRect(window, &all);
            FillRect(dc, &all, brush(kDark.back));
            return TRUE;
        }
        case WM_CTLCOLORDLG:
        case WM_CTLCOLORBTN:
        case WM_CTLCOLORSTATIC:
            return result(colours(dc, !IsWindowEnabled(control)     ? kDark.disabled
                                      : isClass(control, WC_LINK) ? kDark.link
                                                                  : kDark.text,
                                  kDark.back));
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORLISTBOX:
            return result(colours(dc, kDark.text, kDark.field));
        case WM_NOTIFY:
            if (const auto &note = *reinterpret_cast<const NMHDR *>(lParam);
                note.code == static_cast<UINT>(NM_CUSTOMDRAW) && isClass(note.hwndFrom, WC_BUTTONW))
                return drawButton(*reinterpret_cast<const NMCUSTOMDRAW *>(lParam));
            return std::nullopt;
    }
    return std::nullopt;
}

INT_PTR themeDialogMessage(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam) {
    const auto result = themeMessage(dialog, message, wParam, lParam);
    if (!result) return FALSE;
    if (message >= WM_CTLCOLORMSGBOX && message <= WM_CTLCOLORSTATIC) return *result;
    SetWindowLongPtrW(dialog, DWLP_MSGRESULT, *result);
    return TRUE;
}

HBRUSH markedColours(HDC dc) {
    if (dark) return colours(dc, kDark.markedText, kDark.marked);
    SetTextColor(dc, GetSysColor(COLOR_HIGHLIGHTTEXT));
    SetBkColor(dc, GetSysColor(COLOR_HIGHLIGHT));
    return GetSysColorBrush(COLOR_HIGHLIGHT);
}

HBRUSH messageColours(HDC dc) {
    if (dark) return colours(dc, kDark.text, kDark.field);
    SetTextColor(dc, GetSysColor(COLOR_WINDOWTEXT));
    SetBkColor(dc, GetSysColor(COLOR_WINDOW));
    return GetSysColorBrush(COLOR_WINDOW);
}

PictureColours pictureColours() {
    if (dark)
        return {.around = kDark.back, .body = kDark.field, .bodyEdge = kDark.disabledEdge, .cap = kDark.button,
                .capEdge = kDark.edge, .text = kDark.text, .muted = kDark.muted, .chosen = kDark.accent,
                .marked = kDark.marked, .markedText = kDark.markedText, .focus = kDark.focus};
    // A cap is as a box to type in is: of its edge, its words and those that are greyed, each is one that the system
    // keeps readable on it, in high contrast too. The keypad under the caps is for the eye only.
    const COLORREF marked = GetSysColor(COLOR_HIGHLIGHT);
    return {.around = GetSysColor(COLOR_BTNFACE), .body = GetSysColor(COLOR_3DLIGHT),
            .bodyEdge = GetSysColor(COLOR_BTNSHADOW), .cap = GetSysColor(COLOR_WINDOW),
            .capEdge = GetSysColor(COLOR_GRAYTEXT), .text = GetSysColor(COLOR_WINDOWTEXT),
            .muted = GetSysColor(COLOR_GRAYTEXT), .chosen = marked, .marked = marked,
            .markedText = GetSysColor(COLOR_HIGHLIGHTTEXT), .focus = GetSysColor(COLOR_WINDOWTEXT)};
}

void drawSwatch(const DRAWITEMSTRUCT &item, COLORREF colour) {
    RECT r = item.rcItem;
    const bool focused = item.itemState & ODS_FOCUS && !(item.itemState & ODS_NOFOCUSRECT);
    const int inset = std::max(2, static_cast<int>(r.bottom - r.top - 4) / 7);
    if (dark) {
        fill(item.hDC, r, item.itemState & ODS_SELECTED ? kDark.pressed : kDark.button);
        frame(item.hDC, r, focused ? kDark.focus : kDark.edge, focused ? 2 : 1);
        InflateRect(&r, -2 - inset, -2 - inset);
        fill(item.hDC, r, colour);
        frame(item.hDC, r, kDark.edge);
        return;
    }
    FillRect(item.hDC, &r, GetSysColorBrush(COLOR_BTNFACE));
    DrawEdge(item.hDC, &r, item.itemState & ODS_SELECTED ? EDGE_SUNKEN : EDGE_RAISED, BF_RECT | BF_ADJUST);
    InflateRect(&r, -inset, -inset);
    SetDCBrushColor(item.hDC, colour);
    FillRect(item.hDC, &r, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    FrameRect(item.hDC, &r, GetSysColorBrush(COLOR_BTNSHADOW));
    if (focused) {
        InflateRect(&r, 1, 1);
        SetTextColor(item.hDC, RGB(0, 0, 0));
        DrawFocusRect(item.hDC, &r);
    }
}

}  // namespace tl
