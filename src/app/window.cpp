#include "app/window.h"

#include <commctrl.h>
#include <commdlg.h>
#include <initguid.h>  // so that PROPID_ACC_NAME is defined here
#include <oleacc.h>

#include <algorithm>
#include <cstdlib>

#include "app/about.h"
#include "app/controls.h"
#include "app/fit.h"
#include "app/labels.h"
#include "app/message.h"
#include "app/resource.h"
#include "app/theme.h"
#include "tools/tool.h"

namespace tl {
namespace {

constexpr Status kRows[] = {Status::Running, Status::Attention, Status::Done, Status::Failed};

// The look of a row, in the same order. Each by its name: CodeQL cannot read a member that is reached through a
// pointer to it, and holds what comes of that to be unset.
template <typename AllLooks>
auto &lookOf(AllLooks &looks, size_t row) {
    switch (row) {
        case 0: return looks.running;
        case 1: return looks.attention;
        case 2: return looks.done;
        default: return looks.failed;
    }
}

// The styles of a look, in the order of the list that offers them.
struct Style {
    const wchar_t *name;
    uint8_t mode, sweep;
};
constexpr Style kStyles[] = {{L"Solid", kStaticMode, kNoSweep},
                             {L"Pulse", kPulseMode, kNoSweep},
                             {L"Sweep", kPulseMode, kSweep},
                             {L"Sweep there and back", kPulseMode, kSweepBack}};
// When to tell of a chat that waits, in the order of the list that offers them.
constexpr std::pair<const wchar_t *, AlertWhen> kAlerts[] = {{L"Never", AlertWhen::Off},
                                                             {L"When its app is not in front", AlertWhen::Away},
                                                             {L"Always", AlertWhen::Always}};
// The colours offered by name; any other is chosen in the colour dialog.
struct Preset {
    const wchar_t *name;
    COLORREF colour;
};
constexpr Preset kPresets[] = {{L"Red", RGB(0xFF, 0x00, 0x00)},    {L"Orange", RGB(0xFF, 0x80, 0x00)},
                               {L"Yellow", RGB(0xFF, 0xFF, 0x00)}, {L"Green", RGB(0x00, 0xFF, 0x00)},
                               {L"Cyan", RGB(0x00, 0xFF, 0xFF)},   {L"Blue", RGB(0x00, 0x00, 0xFF)},
                               {L"Purple", RGB(0x80, 0x00, 0xFF)}, {L"Pink", RGB(0xFF, 0x00, 0x80)},
                               {L"White", RGB(0xFF, 0xFF, 0xFF)}};
constexpr int kPresetSpan = 16;
static_assert(std::size(kPresets) <= kPresetSpan);
constexpr int kLightsPage = 0, kKeysPage = 1, kToolsPage = 2;
constexpr ULONGLONG kLinksOpen = 3000;
constexpr UINT_PTR kMinutesTimer = 1;
constexpr UINT kTypingPause = 600;  // milliseconds
constexpr UINT kFit = WM_APP + 22;  // to itself: its scale has changed
// In dialog units.
constexpr int kLowestProblem = 13, kProblem = 34;

// The page a control of the window is on, or nothing for one that every page has.
std::optional<int> pageOf(int id) {
    switch (id) {
        case IDC_KEYPAD:
        case IDC_STATUS:
        case IDC_TABS:
        case IDC_PROBLEM:
        case IDC_STARTUP:
        case IDC_ABOUT:
        case IDCANCEL:
            return std::nullopt;
        case IDC_TOOLLIST:
        case IDC_TOOLSNOTE:
            return kToolsPage;
    }
    return id >= IDC_KEYS && id < IDC_KEYS_END ? kKeysPage : kLightsPage;
}

int minutesTyped(HWND dialog, int otherwise) {
    BOOL number = FALSE;
    const UINT typed = GetDlgItemInt(dialog, IDC_MINUTES, &number, FALSE);
    return number ? static_cast<int>(std::clamp(typed, 1u, 60u)) : otherwise;
}

// Windows' colour dialog hands its messages to this first.
UINT_PTR CALLBACK colourDialog(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message != WM_INITDIALOG) return static_cast<UINT_PTR>(themeDialogMessage(dialog, message, wParam, lParam));
    followTheme(dialog);
    return TRUE;
}

}  // namespace

Model::Model(Engine &e, Hands &h, Connections &c, std::filesystem::path data,
             std::function<bool(const std::string &)> o)
    : engine(e), hands(h), connections(c), config(e.loadedConfig()), links(allTools().size()),
      accepted(allTools().size()), open(std::move(o)), data_(std::move(data)) {}

void Model::readLinks(ULONGLONG age) {
    const ULONGLONG now = GetTickCount64();
    if (linksRead_ && now - *linksRead_ < age) return;
    linksRead_ = now;
    for (size_t i = 0; i < links.size(); i++) {
        links[i] = connections.linkState(*allTools()[i]);
        accepted[i] = windowOpen ? connections.accepted(*allTools()[i]) : std::nullopt;
    }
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
    model_.windowOpen = true;
    model_.readLinks();
    front_ = keysShown_ = false;
    const INITCOMMONCONTROLSEX tabs{sizeof tabs, ICC_TAB_CLASSES};
    InitCommonControlsEx(&tabs);
    ToolList::registerClass(instance_);
    KeysPage::registerClasses(instance_);
    if (!CreateDialogParamW(instance_, MAKEINTRESOURCEW(IDD_SETTINGS), nullptr, proc,
                            reinterpret_cast<LPARAM>(this))) {
        model_.windowOpen = false;
        return;
    }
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
                showPage(TabCtrl_GetCurSel(note.hwndFrom));
            break;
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
            PostMessageW(dialog_, kFit, 0, 0);
            return FALSE;  // the dialog still has to scale itself
        case kFit:
            fitHeight();
            return TRUE;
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
            model_.windowOpen = false;
            return FALSE;
    }
    return themeDialogMessage(dialog_, message, wParam, lParam);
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
    auto names = tools_.buttonNames();
    for (const auto &[id, text] : KeysPage::buttonNames()) names.emplace_back(item(id), text);
    for (size_t i = 0; i < std::size(kRows); i++)
        names.emplace_back(item(IDC_TRY + static_cast<int>(i)), L"Try " + status_text(kRows[i], false));
    // A list is otherwise called after what stands before it, which here is the colour, and on the page of the keys
    // nothing that names it.
    for (size_t i = 0; i < std::size(kRows); i++)
        names.emplace_back(item(IDC_STYLE + static_cast<int>(i)), status_text(kRows[i], false) + L" style");
    IAccPropServices *services = nullptr;
    if (FAILED(CoCreateInstance(CLSID_AccPropServices, nullptr, CLSCTX_INPROC_SERVER, IID_IAccPropServices,
                                reinterpret_cast<void **>(&services))))
        return;  // they are then called what they say
    for (const auto &[button, text] : names) {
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
    std::vector<std::pair<bool, std::wstring>> tools;
    for (size_t i = 0; i < allTools().size(); i++)
        tools.emplace_back(model_.links[i].first == Link::Connected, allTools()[i]->name);
    tools_.build(instance_, item(IDC_TOOLLIST), listed_order(tools));
    fitHeight();
    nameButtons(true);
    const HWND tabs = GetDlgItem(dialog_, IDC_TABS);
    int at = 0;
    for (const wchar_t *name : {L"Status lights", L"Keys and dial", L"AI tools"}) {
        TCITEMW tab{};
        tab.mask = TCIF_TEXT;
        tab.pszText = const_cast<wchar_t *>(name);  // which it only reads
        TabCtrl_InsertItem(tabs, at++, &tab);
    }
    keys_.build(dialog_);
    for (size_t i = 0; i < std::size(kRows); i++)
        for (const Style &style : kStyles)
            SendDlgItemMessageW(dialog_, IDC_STYLE + static_cast<int>(i), CB_ADDSTRING, 0,
                                reinterpret_cast<LPARAM>(style.name));
    for (const auto &[name, when] : kAlerts)
        SendDlgItemMessageW(dialog_, IDC_ALERT, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(name));
    showPage(kLightsPage);
    SendDlgItemMessageW(dialog_, IDC_MINUTES, EM_SETLIMITTEXT, 2, 0);
    fill();
    followTheme(dialog_);

    // Centred on the screen it opens on, now that it has its height.
    RECT window{};
    GetWindowRect(dialog_, &window);
    MONITORINFO monitor{sizeof monitor, {}, {}, 0};
    GetMonitorInfoW(MonitorFromWindow(dialog_, MONITOR_DEFAULTTOPRIMARY), &monitor);
    const RECT &area = monitor.rcWork;
    SetWindowPos(dialog_, nullptr, (area.left + area.right - (window.right - window.left)) / 2,
                 std::max(area.top, (area.top + area.bottom - (window.bottom - window.top)) / 2), 0, 0,
                 SWP_NOSIZE | SWP_NOZORDER);
}

void SettingsWindow::showPage(int page) {
    page_ = page;
    keysShown_ = page == kKeysPage;
    for (HWND child = GetWindow(dialog_, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
        const int id = GetDlgCtrlID(child);
        if (const auto on = pageOf(id)) ShowWindow(child, *on == page && shownOnItsPage(id) ? SW_SHOWNA : SW_HIDE);
    }
    watchKeys();
}

// The note about sweeps is there only while a look sweeps, and the page of the keys knows about its own.
bool SettingsWindow::shownOnItsPage(int id) const {
    if (id >= IDC_KEYS && id < IDC_KEYS_END) return keys_.shows(id);
    if (id != IDC_SWEEPNOTE) return true;
    for (size_t row = 0; row < std::size(kRows); row++)
        if (lookOf(model_.config.looks, row).sweep) return true;
    return false;
}

void SettingsWindow::watchKeys() { keys_.watch(dialog_ && keysShown_ && front_ && !IsIconic(dialog_)); }

// The height of the box of problems, and with it of the window: as much as the screen has room for.
void SettingsWindow::fitHeight() {
    const HWND list = item(IDC_TOOLLIST), problem = item(IDC_PROBLEM);
    RECT window{}, now{}, box{}, boxes{0, kLowestProblem, 0, kProblem};
    GetWindowRect(dialog_, &window);
    GetWindowRect(list, &now);
    GetWindowRect(problem, &box);
    MapDialogRect(dialog_, &boxes);
    MONITORINFO monitor{sizeof monitor, {}, {}, 0};
    GetMonitorInfoW(MonitorFromWindow(dialog_, MONITOR_DEFAULTTOPRIMARY), &monitor);
    const int height = window.bottom - window.top, listed = now.bottom - now.top, boxed = box.bottom - box.top;
    const int room = monitor.rcWork.bottom - monitor.rcWork.top - (height - listed - boxed);
    // The pages are as high as the list, which is as high as the page of the keys needs.
    const Heights heights = shareHeight(room, listed, listed, boxes.bottom, boxes.top);
    if (heights.problem != boxed) {
        int down = 0;
        for (HWND child = problem; child; child = GetWindow(child, GW_HWNDNEXT)) {
            RECT r{};
            GetWindowRect(child, &r);
            MapWindowPoints(nullptr, dialog_, reinterpret_cast<POINT *>(&r), 2);
            SetWindowPos(child, nullptr, r.left, r.top + down, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
            if (child == problem) down = heights.problem - boxed;
        }
        SetWindowPos(dialog_, nullptr, 0, 0, window.right - window.left, height + down,
                     SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        SetWindowPos(problem, nullptr, 0, 0, box.right - box.left, heights.problem,
                     SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
    tools_.layOut();
}

// Puts what is configured into the controls.
void SettingsWindow::fill() {
    KillTimer(dialog_, kMinutesTimer);  // the box is about to show what is in force
    filling_ = true;
    for (size_t i = 0; i < std::size(kRows); i++) {
        const Look &look = lookOf(model_.config.looks, i);
        int chosen = 0;
        for (int style = 0; style < static_cast<int>(std::size(kStyles)); style++)
            if (kStyles[style].mode == look.mode && kStyles[style].sweep == look.sweep) chosen = style;
        SendDlgItemMessageW(dialog_, IDC_STYLE + static_cast<int>(i), CB_SETCURSEL, static_cast<WPARAM>(chosen), 0);
        InvalidateRect(GetDlgItem(dialog_, IDC_COLOUR + static_cast<int>(i)), nullptr, TRUE);
    }
    SetDlgItemInt(dialog_, IDC_MINUTES, static_cast<UINT>(model_.config.clearMinutes), FALSE);
    for (size_t i = 0; i < std::size(kAlerts); i++)
        if (kAlerts[i].second == model_.config.alert) SendDlgItemMessageW(dialog_, IDC_ALERT, CB_SETCURSEL, i, 0);
    CheckDlgButton(dialog_, IDC_ALERTSOUND, model_.config.alertSound ? BST_CHECKED : BST_UNCHECKED);
    const bool alerts = model_.config.alert != AlertWhen::Off;
    // As the wheel over the choice of the alert leaves the focus where it was. See refresh().
    if (!alerts && GetFocus() == item(IDC_ALERTSOUND))
        SendMessageW(dialog_, WM_NEXTDLGCTL, reinterpret_cast<WPARAM>(item(IDC_ALERT)), TRUE);
    EnableWindow(item(IDC_ALERTSOUND), alerts);
    CheckDlgButton(dialog_, IDC_STARTUP, model_.connections.startsWithWindows() ? BST_CHECKED : BST_UNCHECKED);
    if (page_ == kLightsPage) ShowWindow(item(IDC_SWEEPNOTE), shownOnItsPage(IDC_SWEEPNOTE) ? SW_SHOWNA : SW_HIDE);
    filling_ = false;
}

void SettingsWindow::refresh(const Snapshot &snapshot) {
    if (!dialog_) return;
    model_.readLinks(kLinksOpen);
    setText(item(IDC_KEYPAD), keypad_line_text(snapshot.keypad, snapshot.restoreOwed));
    setText(item(IDC_STATUS), L"Status: " + status_text(snapshot.shown, snapshot.paused));
    if (tools_.refresh(model_.links, model_.accepted, snapshot.secondsSinceHeard)) nameButtons(true);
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
    setText(box, text);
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
    if (id >= IDC_STYLE && id < IDC_STYLE + static_cast<int>(std::size(kRows))) {
        const LRESULT chosen = SendDlgItemMessageW(dialog_, id, CB_GETCURSEL, 0, 0);
        if (filling_ || code != CBN_SELCHANGE || chosen < 0 || chosen >= static_cast<LRESULT>(std::size(kStyles))) return;
        Look &look = lookOf(config.looks, static_cast<size_t>(id - IDC_STYLE));
        look.mode = kStyles[chosen].mode;
        look.sweep = kStyles[chosen].sweep;
        model_.configChanged();
        fill();  // the note about sweeps comes and goes
        changedByUser();
        return;
    }
    if (id == IDC_ALERT) {
        const LRESULT chosen = SendDlgItemMessageW(dialog_, id, CB_GETCURSEL, 0, 0);
        if (filling_ || code != CBN_SELCHANGE || chosen < 0 || chosen >= static_cast<LRESULT>(std::size(kAlerts))) return;
        config.alert = kAlerts[chosen].second;
        model_.configChanged();
        fill();  // the sound goes with it
        changedByUser();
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
        config.looks = Looks{};  // the keys are not this button's, nor is the alert
        config.clearMinutes = Config{}.clearMinutes;
        model_.configChanged();
        fill();
        changedByUser();
    } else if (id == IDC_ALERTSOUND) {
        config.alertSound = IsDlgButtonChecked(dialog_, IDC_ALERTSOUND) == BST_CHECKED;
        model_.configChanged();
        changedByUser();
    } else if (id == IDC_STARTUP) {
        const bool start = IsDlgButtonChecked(dialog_, IDC_STARTUP) == BST_CHECKED;
        model_.attempt([&] { model_.connections.setStartsWithWindows(start); });
        fill();  // show what Windows now has
        changedByUser();
    } else if (id >= IDC_COLOUR && id < IDC_COLOUR + static_cast<int>(std::size(kRows))) {
        colourMenu(static_cast<size_t>(id - IDC_COLOUR));
    } else if (id >= IDC_PICKCOLOUR && id < IDC_PICKCOLOUR + static_cast<int>(std::size(kRows))) {
        chooseColour(static_cast<size_t>(id - IDC_PICKCOLOUR));
    } else if (id >= IDC_PRESET && id < IDC_PRESET + kPresetSpan * static_cast<int>(std::size(kRows))) {
        const size_t preset = static_cast<size_t>((id - IDC_PRESET) % kPresetSpan);
        if (preset < std::size(kPresets))
            setColour(static_cast<size_t>((id - IDC_PRESET) / kPresetSpan), kPresets[preset].colour);
    } else if (id >= IDC_TRY && id < IDC_TRY + static_cast<int>(std::size(kRows))) {
        model_.engine.preview(kRows[id - IDC_TRY]);
    } else if (id == IDC_ABOUT) {
        showAbout(instance_, dialog_, model_.open);  // the app may have quit meanwhile, as after a message box
    } else if (const auto tool = tools_.toolOf(id)) {
        toggle(*tool);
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
    if (!done || connected) return;
    // A tool whose user has something to do there can be opened from the message. The app may have quit while that
    // was up, unless the button was chosen: nothing of this window may be used after it.
    const HINSTANCE instance = instance_;
    const HWND dialog = dialog_;
    const auto open = model_.open;
    const bool accepted = model_.accepted[index] == true;  // not so if it could not be told
    const wchar_t *note = accepted && tool.acceptedNote ? tool.acceptedNote : tool.connectedNote;
    const bool opens = tool.accepted && !accepted && tool.app && tool.app->newLink;
    const std::wstring other = opens ? L"Open " + std::wstring(tool.name) : L"";
    if (showMessage(instance, dialog, note, MB_ICONINFORMATION, other) && !open(tool.app->newLink))
        showMessage(instance, dialog,
                    L"The " + std::wstring(tool.name) + L" app could not be opened. If you use " + tool.name +
                        L" in a terminal, start it there.",
                    MB_ICONWARNING);
}

void SettingsWindow::colourMenu(size_t index) {
    const Look &look = lookOf(model_.config.looks, static_cast<size_t>(index));
    const COLORREF now = RGB(look.r, look.g, look.b);
    const HMENU menu = CreatePopupMenu();
    if (!menu) return;
    // Each colour of the list with a square of it beside its name.
    const int side = MulDiv(14, static_cast<int>(GetDpiForWindow(dialog_)), 96);
    const HDC screen = GetDC(nullptr), paint = CreateCompatibleDC(screen);
    std::vector<HBITMAP> squares;
    bool listed = false;
    for (size_t i = 0; i < std::size(kPresets); i++) {
        const HBITMAP square = CreateCompatibleBitmap(screen, side, side);
        const HGDIOBJ before = SelectObject(paint, square);
        const RECT all{0, 0, side, side}, inner{1, 1, side - 1, side - 1};
        FillRect(paint, &all, static_cast<HBRUSH>(GetStockObject(GRAY_BRUSH)));
        const HBRUSH brush = CreateSolidBrush(kPresets[i].colour);
        FillRect(paint, &inner, brush);
        DeleteObject(brush);
        SelectObject(paint, before);
        squares.push_back(square);
        const bool chosen = kPresets[i].colour == now;
        listed |= chosen;
        MENUITEMINFOW item{};
        item.cbSize = sizeof item;
        item.fMask = MIIM_ID | MIIM_STRING | MIIM_BITMAP | MIIM_STATE;
        item.wID = static_cast<UINT>(IDC_PRESET + kPresetSpan * static_cast<int>(index) + static_cast<int>(i));
        item.dwTypeData = const_cast<wchar_t *>(kPresets[i].name);  // which it only reads
        item.hbmpItem = square;
        item.fState = chosen ? MFS_CHECKED : 0;
        InsertMenuItemW(menu, static_cast<UINT>(i), TRUE, &item);
    }
    DeleteDC(paint);
    ReleaseDC(nullptr, screen);
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING | (listed ? 0 : MF_CHECKED), static_cast<UINT_PTR>(IDC_PICKCOLOUR) + index,
                L"Other colour\u2026");
    RECT button{};
    GetWindowRect(item(IDC_COLOUR + static_cast<int>(index)), &button);
    const int chosen = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_LEFTALIGN | TPM_TOPALIGN, button.left,
                                      button.bottom, 0, dialog_, nullptr);
    DestroyMenu(menu);
    for (const HBITMAP square : squares) DeleteObject(square);
    if (chosen && dialog_) command(chosen, BN_CLICKED);  // not if it was closed from the tray meanwhile
}

void SettingsWindow::setColour(size_t index, COLORREF colour) {
    Look &look = lookOf(model_.config.looks, static_cast<size_t>(index));
    look.r = GetRValue(colour);
    look.g = GetGValue(colour);
    look.b = GetBValue(colour);
    model_.configChanged();
    fill();
    changedByUser();
}

void SettingsWindow::chooseColour(size_t index) {
    const Look before = lookOf(model_.config.looks, static_cast<size_t>(index));
    CHOOSECOLORW choice{};
    choice.lStructSize = sizeof choice;
    choice.hwndOwner = dialog_;
    choice.rgbResult = RGB(before.r, before.g, before.b);
    choice.lpCustColors = custom_;
    choice.Flags = CC_RGBINIT | CC_FULLOPEN | CC_ENABLEHOOK;
    choice.lpfnHook = colourDialog;
    if (!ChooseColorW(&choice) || !dialog_) return;  // cancelled, or closed from the tray meanwhile
    setColour(index, choice.rgbResult);
}

// A button that is a swatch of the colour; its text, not drawn, names it to screen readers.
void SettingsWindow::drawColour(const DRAWITEMSTRUCT &item) {
    const int row = static_cast<int>(item.CtlID) - IDC_COLOUR;
    if (row < 0 || row >= static_cast<int>(std::size(kRows))) return;
    const Look &look = lookOf(model_.config.looks, static_cast<size_t>(row));
    drawSwatch(item, RGB(look.r, look.g, look.b));
}

}  // namespace tl
