#include "app/window.h"

#include <commctrl.h>
#include <commdlg.h>
#include <initguid.h>  // so that PROPID_ACC_NAME is defined here
#include <oleacc.h>

#include <algorithm>
#include <cstdlib>

#include "app/labels.h"
#include "app/resource.h"
#include "tools/tool.h"

namespace tl {
namespace {

constexpr std::pair<Status, Look Looks::*> kRows[] = {{Status::Running, &Looks::running},
                                                      {Status::Attention, &Looks::attention},
                                                      {Status::Done, &Looks::done},
                                                      {Status::Failed, &Looks::failed}};
constexpr uint8_t kStatic = 0x00, kPulse = 0x02;
constexpr ULONGLONG kLinksOpen = 3000;
constexpr UINT_PTR kMinutesTimer = 1;
constexpr UINT kTypingPause = 600;  // milliseconds

int toolId(size_t tool, int part) { return IDC_TOOL + static_cast<int>(tool) * IDC_TOOL_SPAN + part; }
enum ToolPart { kName, kText, kButton, kCannot };

int minutesTyped(HWND dialog, int otherwise) {
    BOOL number = FALSE;
    const UINT typed = GetDlgItemInt(dialog, IDC_MINUTES, &number, FALSE);
    return number ? static_cast<int>(std::clamp(typed, 1u, 60u)) : otherwise;
}

}  // namespace

Model::Model(Engine &e, Hands &h, Connections &c, std::filesystem::path data)
    : engine(e), hands(h), connections(c), config(e.loadedConfig()), links(allTools().size()),
      data_(std::move(data)) {}

void Model::readLinks(ULONGLONG age) {
    const ULONGLONG now = GetTickCount64();
    if (linksRead_ && now - *linksRead_ < age) return;
    linksRead_ = now;
    for (size_t i = 0; i < links.size(); i++) links[i] = connections.linkState(*allTools()[i]);
}

std::vector<std::string> Model::problems(const Snapshot &snapshot) const {
    std::vector<std::string> all;
    for (const auto &problem : {snapshot.problem, snapshot.keysProblem, hands.problem()})
        if (problem) all.push_back(*problem);
    return all;
}

std::optional<std::string> Model::problem(const Snapshot &snapshot) const {
    if (const auto all = problems(snapshot); !all.empty()) return all.front();
    for (const auto &[link, text] : links)
        if (link == Link::Problem) return text;
    return std::nullopt;
}

bool Model::attempt(const std::function<void()> &action) {
    try {
        action();
        actionProblem.clear();
        return true;
    } catch (const std::exception &e) {
        actionProblem = e.what();
        return false;
    }
}

void Model::configChanged() {
    attempt([this] {
        engine.setConfig(config);  // applies for this run even if it cannot be kept
        try {
            saveConfig(data_, config);
        } catch (const FileError &e) {
            throw FileError(std::string("The settings could not be saved. ") + e.what());
        }
    });
}

SettingsWindow::SettingsWindow(HINSTANCE instance, Model &model, std::function<void()> changed)
    : instance_(instance), model_(model), changed_(std::move(changed)),
      keys_(instance, model, [this] { changedByUser(); }) {}

void SettingsWindow::open() {
    if (dialog_) {
        // A colour dialog or message box of ours may be in front of it.
        const HWND front = GetLastActivePopup(dialog_);
        ShowWindow(dialog_, IsIconic(dialog_) ? SW_RESTORE : SW_SHOW);
        SetForegroundWindow(front);
        return;
    }
    model_.readLinks();
    front_ = keysShown_ = false;
    const INITCOMMONCONTROLSEX tabs{sizeof tabs, ICC_TAB_CLASSES};
    InitCommonControlsEx(&tabs);
    if (!CreateDialogParamW(instance_, MAKEINTRESOURCEW(IDD_SETTINGS), nullptr, proc,
                            reinterpret_cast<LPARAM>(this)))
        return;
    model_.engine.setWindowOpen(true);
    refresh(model_.engine.snapshot());
    ShowWindow(dialog_, SW_SHOW);
    SetForegroundWindow(dialog_);
}

void SettingsWindow::close() {
    if (!dialog_) return;
    commitMinutes();
    keys_.closing();
    DestroyWindow(dialog_);
}

INT_PTR CALLBACK SettingsWindow::proc(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_INITDIALOG) {
        SetWindowLongPtrW(dialog, DWLP_USER, lParam);
        reinterpret_cast<SettingsWindow *>(lParam)->dialog_ = dialog;
    }
    auto *self = reinterpret_cast<SettingsWindow *>(GetWindowLongPtrW(dialog, DWLP_USER));
    if (!self) return FALSE;
    try {
        return self->message(message, wParam, lParam);
    } catch (const std::exception &) {
        return FALSE;  // out of memory: this message is lost, the app stays up
    }
}

INT_PTR SettingsWindow::message(UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
        case WM_INITDIALOG:
            build();
            return TRUE;
        case WM_COMMAND:
            command(LOWORD(wParam), HIWORD(wParam));
            return TRUE;
        case WM_CLOSE:
            close();
            return TRUE;
        case WM_DRAWITEM:
            drawColour(*reinterpret_cast<const DRAWITEMSTRUCT *>(lParam));
            return TRUE;
        case WM_NOTIFY:
            if (const auto &note = *reinterpret_cast<const NMHDR *>(lParam);
                note.idFrom == IDC_TABS && note.code == static_cast<UINT>(TCN_SELCHANGE))
                showPage(TabCtrl_GetCurSel(note.hwndFrom) == 1);
            return TRUE;
        // The first says that this window has come to the front, though another of the app's may have been there
        // before; the second that the whole app has come or gone, so a dialog of this window still counts.
        case WM_ACTIVATE:
        case WM_ACTIVATEAPP:
            if (message == WM_ACTIVATEAPP) front_ = wParam != FALSE;
            else if (LOWORD(wParam) != WA_INACTIVE) front_ = true;
            watchKeys();
            return FALSE;
        case WM_SIZE:  // minimised, or back again
            watchKeys();
            return FALSE;
        case WM_CTLCOLORSTATIC:
            return reinterpret_cast<INT_PTR>(
                keys_.colour(reinterpret_cast<HWND>(lParam), reinterpret_cast<HDC>(wParam)));
        case WM_TIMER:
            if (wParam == kMinutesTimer) commitMinutes();
            else keys_.message(message, wParam);
            return TRUE;
        case KeysPage::kSeen:
        case KeysPage::kListClosed:
            keys_.message(message, wParam);
            return TRUE;
        case WM_DPICHANGED:
            loadIcons(HIWORD(wParam));
            return FALSE;  // the dialog still has to scale itself
        case WM_DESTROY:
            keys_.closed();
            nameButtons(false);
            model_.actionProblem.clear();  // it was about something done in this window
            dialog_ = nullptr;
            for (HICON &icon : icons_) {
                if (icon) DestroyIcon(icon);
                icon = nullptr;
            }
            model_.engine.setWindowOpen(false);
            return FALSE;
    }
    return FALSE;
}

void SettingsWindow::loadIcons(UINT dpi) {
    const std::pair<WPARAM, int> sizes[] = {{ICON_SMALL, SM_CXSMICON}, {ICON_BIG, SM_CXICON}};
    for (int i = 0; i < 2; i++) {
        const int size = GetSystemMetricsForDpi(sizes[i].second, dpi);
        const HICON old = icons_[i];
        icons_[i] = static_cast<HICON>(
            LoadImageW(instance_, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON, size, size, LR_DEFAULTCOLOR));
        SendMessageW(dialog_, WM_SETICON, sizes[i].first, reinterpret_cast<LPARAM>(icons_[i]));
        if (old) DestroyIcon(old);
    }
}

void SettingsWindow::nameButtons(bool name) {
    auto names = KeysPage::buttonNames();
    for (size_t i = 0; i < std::size(kRows); i++)
        names.emplace_back(IDC_TRY + static_cast<int>(i), L"Try " + status_text(kRows[i].first, false));
    IAccPropServices *services = nullptr;
    if (FAILED(CoCreateInstance(CLSID_AccPropServices, nullptr, CLSCTX_INPROC_SERVER, IID_IAccPropServices,
                                reinterpret_cast<void **>(&services))))
        return;  // they are then called what they say
    for (const auto &[id, text] : names) {
        const HWND button = GetDlgItem(dialog_, id);
        const MSAAPROPID property = PROPID_ACC_NAME;
        if (name)
            services->SetHwndPropStr(button, static_cast<DWORD>(OBJID_CLIENT), CHILDID_SELF, property,
                                     text.c_str());
        else
            services->ClearHwndProps(button, static_cast<DWORD>(OBJID_CLIENT), CHILDID_SELF, &property, 1);
    }
    services->Release();
}

void SettingsWindow::build() {
    loadIcons(GetDpiForWindow(dialog_));
    nameButtons(true);
    addToolRows();
    const HWND tabs = GetDlgItem(dialog_, IDC_TABS);
    int at = 0;
    for (const wchar_t *name : {L"Status lights", L"Keys and dial"}) {
        TCITEMW tab{};
        tab.mask = TCIF_TEXT;
        tab.pszText = const_cast<wchar_t *>(name);  // which it only reads
        TabCtrl_InsertItem(tabs, at++, &tab);
    }
    keys_.build(dialog_);
    showPage(false);
    SendDlgItemMessageW(dialog_, IDC_MINUTES, EM_SETLIMITTEXT, 2, 0);
    fill();

    // Centred on the screen it opens on, now that it has its height.
    RECT window{};
    GetWindowRect(dialog_, &window);
    MONITORINFO monitor{sizeof monitor, {}, {}, 0};
    GetMonitorInfoW(MonitorFromWindow(dialog_, MONITOR_DEFAULTTOPRIMARY), &monitor);
    const RECT &area = monitor.rcWork;
    SetWindowPos(dialog_, nullptr, (area.left + area.right - (window.right - window.left)) / 2,
                 (area.top + area.bottom - (window.bottom - window.top)) / 2, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
}

void SettingsWindow::showPage(bool keys) {
    keysShown_ = keys;
    for (HWND child = GetWindow(dialog_, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
        const int id = GetDlgCtrlID(child);
        const bool onBoth = id == IDC_KEYPAD || id == IDC_STATUS || id == IDC_TABS || id == IDC_PROBLEM ||
                            id == IDC_STARTUP || id == IDCANCEL;
        if (!onBoth) ShowWindow(child, (id >= IDC_KEYS && id < IDC_KEYS_END) == keys ? SW_SHOWNA : SW_HIDE);
    }
    watchKeys();
}

void SettingsWindow::watchKeys() { keys_.watch(dialog_ && keysShown_ && front_ && !IsIconic(dialog_)); }

void SettingsWindow::addToolRows() {
    const auto pixels = [this](int x, int y, int width, int height) {
        RECT r{x, y, x + width, y + height};
        MapDialogRect(dialog_, &r);
        return r;
    };
    const auto font = reinterpret_cast<HFONT>(SendMessageW(dialog_, WM_GETFONT, 0, 0));
    HWND after = GetDlgItem(dialog_, IDC_TOOLS);  // the Tab order follows the order of the windows
    const auto add = [&](const wchar_t *kind, const std::wstring &text, DWORD style, int id, RECT r) {
        const HWND made = CreateWindowExW(0, kind, text.c_str(), WS_CHILD | WS_VISIBLE | style, r.left, r.top,
                                          r.right - r.left, r.bottom - r.top, dialog_,
                                          reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), instance_, nullptr);
        if (!made) return;
        SendMessageW(made, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
        SetWindowPos(made, after, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        after = made;
    };

    // The controls under the rows were laid out as if there were none: find them before adding any.
    std::vector<HWND> below;
    const HWND lights = GetDlgItem(dialog_, IDC_LIGHTS);
    for (HWND child = lights; child; child = GetWindow(child, GW_HWNDNEXT)) below.push_back(child);

    int y = 47;  // in dialog units
    for (size_t i = 0; i < allTools().size(); i++) {
        const Tool &tool = *allTools()[i];
        add(L"Static", tool.name, SS_NOPREFIX, toolId(i, kName), pixels(11, y + 3, 52, 9));
        add(L"Static", L"", SS_NOPREFIX | SS_ENDELLIPSIS, toolId(i, kText), pixels(65, y + 3, 130, 9));
        add(L"Button", L"Connect", BS_PUSHBUTTON | WS_TABSTOP, toolId(i, kButton), pixels(199, y, 54, 14));
        y += 17;
        if (*tool.cannotReport) {
            add(L"Static", L"Cannot report \"" + std::wstring(tool.cannotReport) + L"\"", SS_NOPREFIX,
                toolId(i, kCannot), pixels(65, y - 2, 188, 9));
            y += 9;
        }
    }

    const int down = pixels(0, y + 4 - 50, 0, 0).top;  // 50 is where "Lights" was laid out
    for (const HWND child : below) {
        RECT r{};
        GetWindowRect(child, &r);
        MapWindowPoints(nullptr, dialog_, reinterpret_cast<POINT *>(&r), 2);
        SetWindowPos(child, nullptr, r.left, r.top + down, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
    RECT window{};
    GetWindowRect(dialog_, &window);
    SetWindowPos(dialog_, nullptr, 0, 0, window.right - window.left, window.bottom - window.top + down,
                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
}

// Puts what is configured into the controls.
void SettingsWindow::fill() {
    KillTimer(dialog_, kMinutesTimer);  // the box is about to show what is in force
    filling_ = true;
    for (size_t i = 0; i < std::size(kRows); i++) {
        const Look &look = model_.config.looks.*kRows[i].second;
        CheckDlgButton(dialog_, IDC_PULSE + static_cast<int>(i), look.mode == kPulse ? BST_CHECKED : BST_UNCHECKED);
        InvalidateRect(GetDlgItem(dialog_, IDC_COLOUR + static_cast<int>(i)), nullptr, TRUE);
    }
    SetDlgItemInt(dialog_, IDC_MINUTES, static_cast<UINT>(model_.config.clearMinutes), FALSE);
    CheckDlgButton(dialog_, IDC_STARTUP, model_.connections.startsWithWindows() ? BST_CHECKED : BST_UNCHECKED);
    filling_ = false;
}

void SettingsWindow::setText(int id, const std::wstring &text) {
    const HWND control = GetDlgItem(dialog_, id);
    std::wstring now(static_cast<size_t>(GetWindowTextLengthW(control)) + 1, L'\0');
    now.resize(static_cast<size_t>(GetWindowTextW(control, now.data(), static_cast<int>(now.size()))));
    if (now != text) SetWindowTextW(control, text.c_str());  // setting it again would flicker
}

void SettingsWindow::refresh(const Snapshot &snapshot) {
    if (!dialog_) return;
    model_.readLinks(kLinksOpen);
    setText(IDC_KEYPAD, keypad_line_text(snapshot.keypad, snapshot.restoreOwed));
    setText(IDC_STATUS, L"Status: " + status_text(snapshot.shown, snapshot.paused));
    for (size_t i = 0; i < allTools().size(); i++) {
        const auto &[link, problem] = model_.links[i];
        const auto heard = snapshot.secondsSinceHeard.find(std::string(allTools()[i]->hook->id));
        setText(toolId(i, kText),
                tool_row_text(link, problem,
                              heard == snapshot.secondsSinceHeard.end() ? std::nullopt
                                                                        : std::optional(heard->second)));
        setText(toolId(i, kButton), link == Link::Connected ? L"Disconnect" : L"Connect");
    }
    const bool connected = snapshot.keypad == Keypad::Connected;
    for (size_t i = 0; i < std::size(kRows); i++) {
        const HWND button = GetDlgItem(dialog_, IDC_TRY + static_cast<int>(i));
        // A disabled control that keeps the focus would leave the keyboard nowhere.
        if (!connected && GetFocus() == button) SendMessageW(dialog_, WM_NEXTDLGCTL, 0, FALSE);
        if ((IsWindowEnabled(button) != FALSE) != connected) EnableWindow(button, connected);
    }
    std::vector<std::pair<std::wstring, std::string>> wrong;
    for (size_t i = 0; i < allTools().size(); i++)
        if (model_.links[i].first == Link::Problem) wrong.emplace_back(allTools()[i]->name, model_.links[i].second);
    showProblems(window_problem_text(model_.actionProblem, model_.problems(snapshot), wrong));
}

void SettingsWindow::showProblems(const std::wstring &text) {
    const HWND box = GetDlgItem(dialog_, IDC_PROBLEM);
    setText(IDC_PROBLEM, text);
    const bool shown = (GetWindowLongPtrW(box, GWL_STYLE) & WS_VISIBLE) != 0;
    if (shown == !text.empty()) return;
    if (shown && GetFocus() == box) SendMessageW(dialog_, WM_NEXTDLGCTL, 0, FALSE);
    ShowWindow(box, shown ? SW_HIDE : SW_SHOWNA);
}

void SettingsWindow::commitMinutes() {
    KillTimer(dialog_, kMinutesTimer);
    const int minutes = minutesTyped(dialog_, model_.config.clearMinutes);
    if (minutes == model_.config.clearMinutes) return;
    model_.config.clearMinutes = minutes;
    model_.configChanged();
    changedByUser();
}

void SettingsWindow::changedByUser() {
    refresh(model_.engine.snapshot());
    changed_();
}

void SettingsWindow::command(int id, int code) {
    Config &config = model_.config;
    if (id == IDC_MINUTES) {
        if (filling_) return;
        if (code == EN_CHANGE) {
            SetTimer(dialog_, kMinutesTimer, kTypingPause, nullptr);  // "1" may be on its way to "15"
        } else if (code == EN_KILLFOCUS) {
            commitMinutes();
            fill();  // an empty or out-of-range box shows what is in force
        }
        return;
    }
    if (keys_.command(id, code) || code != BN_CLICKED) return;

    // Enter on a checkbox or a colour arrives as IDOK: press what has the focus.
    if (id == IDOK) {
        const HWND focus = GetFocus();
        if (GetDlgCtrlID(focus) == IDC_MINUTES) {
            commitMinutes();
            fill();
        }
        else if (focus && IsChild(dialog_, focus))
            SendMessageW(focus, BM_CLICK, 0, 0);
        return;
    }
    if (id == IDCANCEL) {
        close();
    } else if (id == IDC_DEFAULTS) {
        config.looks = Looks{};  // the keys are not this button's
        config.clearMinutes = Config{}.clearMinutes;
        model_.configChanged();
        fill();
        changedByUser();
    } else if (id == IDC_STARTUP) {
        const bool start = IsDlgButtonChecked(dialog_, IDC_STARTUP) == BST_CHECKED;
        model_.attempt([&] { model_.connections.setStartsWithWindows(start); });
        fill();  // show what Windows now has
        changedByUser();
    } else if (id >= IDC_COLOUR && id < IDC_COLOUR + static_cast<int>(std::size(kRows))) {
        chooseColour(static_cast<size_t>(id - IDC_COLOUR));
    } else if (id >= IDC_PULSE && id < IDC_PULSE + static_cast<int>(std::size(kRows))) {
        (config.looks.*kRows[id - IDC_PULSE].second).mode =
            IsDlgButtonChecked(dialog_, id) == BST_CHECKED ? kPulse : kStatic;
        model_.configChanged();
        changedByUser();
    } else if (id >= IDC_TRY && id < IDC_TRY + static_cast<int>(std::size(kRows))) {
        model_.engine.preview(kRows[id - IDC_TRY].first);
    } else {
        for (size_t i = 0; i < allTools().size(); i++)
            if (id == toolId(i, kButton)) toggle(i);
    }
}

void SettingsWindow::toggle(size_t index) {
    const Tool &tool = *allTools()[index];
    model_.readLinks();
    const bool connected = model_.links[index].first == Link::Connected;
    const bool done = model_.attempt([&] {
        if (connected) {
            model_.connections.disconnect(tool);
            model_.engine.forget(std::string(tool.hook->id));
        } else {
            model_.connections.connect(tool);
        }
    });
    model_.readLinks();
    changedByUser();
    if (done && !connected) MessageBoxW(dialog_, tool.connectedNote, L"Tapalight", MB_OK | MB_ICONINFORMATION);
    // The app may have quit while the box was up: nothing may be done here after it.
}

void SettingsWindow::chooseColour(size_t index) {
    const Look before = model_.config.looks.*kRows[index].second;
    CHOOSECOLORW choice{};
    choice.lStructSize = sizeof choice;
    choice.hwndOwner = dialog_;
    choice.rgbResult = RGB(before.r, before.g, before.b);
    choice.lpCustColors = custom_;
    choice.Flags = CC_RGBINIT | CC_FULLOPEN;
    if (!ChooseColorW(&choice) || !dialog_) return;  // cancelled, or closed from the tray meanwhile
    Look &look = model_.config.looks.*kRows[index].second;
    look.r = GetRValue(choice.rgbResult);
    look.g = GetGValue(choice.rgbResult);
    look.b = GetBValue(choice.rgbResult);
    model_.configChanged();
    fill();
    changedByUser();
}

// A button that is a swatch of the colour; its text, not drawn, names it to screen readers.
void SettingsWindow::drawColour(const DRAWITEMSTRUCT &item) {
    const int row = static_cast<int>(item.CtlID) - IDC_COLOUR;
    if (row < 0 || row >= static_cast<int>(std::size(kRows))) return;
    const Look &look = model_.config.looks.*kRows[row].second;
    RECT r = item.rcItem;
    FillRect(item.hDC, &r, GetSysColorBrush(COLOR_BTNFACE));
    DrawEdge(item.hDC, &r, item.itemState & ODS_SELECTED ? EDGE_SUNKEN : EDGE_RAISED, BF_RECT | BF_ADJUST);
    const int inset = std::max(2, static_cast<int>(r.bottom - r.top) / 7);
    InflateRect(&r, -inset, -inset);
    SetDCBrushColor(item.hDC, RGB(look.r, look.g, look.b));
    FillRect(item.hDC, &r, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    FrameRect(item.hDC, &r, GetSysColorBrush(COLOR_BTNSHADOW));
    if (item.itemState & ODS_FOCUS && !(item.itemState & ODS_NOFOCUSRECT)) {
        InflateRect(&r, 1, 1);
        SetTextColor(item.hDC, RGB(0, 0, 0));
        DrawFocusRect(item.hDC, &r);
    }
}

}  // namespace tl
