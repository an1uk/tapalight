#include "app/keys_page.h"

#include <iterator>

#include "app/binding_dialog.h"
#include "app/labels.h"
#include "app/resource.h"
#include "app/window.h"

namespace tl {
namespace {

struct Row {
    Binding Keys::*binding;
    Kind kind;
    const wchar_t *name;
};
constexpr Row kRows[] = {{&Keys::left, Kind::Key, L"Left key"},
                         {&Keys::middle, Kind::Key, L"Middle key"},
                         {&Keys::right, Kind::Key, L"Right key"},
                         {&Keys::press, Kind::Key, L"Dial press"},
                         {&Keys::turn, Kind::Turn, L"Dial turn"}};
constexpr int kCount = static_cast<int>(std::size(kRows));
constexpr int kRowOf[kKeys] = {2, 1, 0, 3, 4, 4};  // by control, in the keypad's own order

constexpr UINT_PTR kChoiceTimer = 2, kLitTimer = 3;
constexpr UINT kChoicePause = 600, kLitFor = 1000;  // milliseconds
constexpr const wchar_t *kHint =
    L"Press a key to find it here. One that still sends its own key is not shown.";

}  // namespace

KeysPage::KeysPage(HINSTANCE instance, Model &model, std::function<void()> changed)
    : instance_(instance), model_(model), changed_(std::move(changed)) {}

void KeysPage::build(HWND dialog) {
    dialog_ = dialog;
    for (int row = 0; row < kCount; row++) {
        const HWND list = GetDlgItem(dialog_, IDC_KEYACTION + row);
        // The arrow keys then open the list instead of choosing, and doing, each action on the way.
        SendMessageW(list, CB_SETEXTENDEDUI, TRUE, 0);
        for (const Action *action : allActions()) {
            if (action->kind != kRows[row].kind) continue;
            const LRESULT at =
                SendMessageW(list, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(action_text(*action).c_str()));
            if (at >= 0) SendMessageW(list, CB_SETITEMDATA, static_cast<WPARAM>(at), reinterpret_cast<LPARAM>(action));
        }
    }
    SetDlgItemTextW(dialog_, IDC_KEYHINT, kHint);
    fill();
}

void KeysPage::fill() {
    KillTimer(dialog_, kChoiceTimer);
    waiting_ = -1;
    std::wstring warnings;
    for (int row = 0; row < kCount; row++) {
        const Binding &binding = model_.config.keys.*kRows[row].binding;
        const Action &action = findAction(binding.action, kRows[row].kind);
        const HWND list = GetDlgItem(dialog_, IDC_KEYACTION + row), more = GetDlgItem(dialog_, IDC_KEYMORE + row);
        const LRESULT count = SendMessageW(list, CB_GETCOUNT, 0, 0);
        for (LRESULT at = 0; at < count; at++) {
            const WPARAM index = static_cast<WPARAM>(at);
            const auto *offered = reinterpret_cast<const Action *>(SendMessageW(list, CB_GETITEMDATA, index, 0));
            if (offered->detail == Detail::Tool) {  // only the one chosen says for which app
                const std::wstring text = offered == &action ? chosen_text(action, binding) : action_text(*offered);
                SendMessageW(list, CB_DELETESTRING, index, 0);
                SendMessageW(list, CB_INSERTSTRING, index, reinterpret_cast<LPARAM>(text.c_str()));
                SendMessageW(list, CB_SETITEMDATA, index, reinterpret_cast<LPARAM>(offered));
            }
            if (offered == &action) SendMessageW(list, CB_SETCURSEL, index, 0);
        }
        EnableWindow(more, action.detail != Detail::None);
        if (*action.warning && warnings.find(action.warning) == std::wstring::npos)
            warnings += (warnings.empty() ? L"" : L" ") + std::wstring(action.warning);
    }
    SetDlgItemTextW(dialog_, IDC_KEYWARNING, warnings.c_str());
}

void KeysPage::watch(bool watching) {
    if (watching == watching_) return;
    watching_ = watching;
    model_.engine.setWatching(watching);
    if (watching)
        model_.hands.setObserver([to = dialog_](int key) { PostMessageW(to, kSeen, static_cast<WPARAM>(key), 0); });
    else
        model_.hands.setObserver(nullptr);
}

const Action &KeysPage::selected(int row) const {
    const HWND list = GetDlgItem(dialog_, IDC_KEYACTION + row);
    const LRESULT at = SendMessageW(list, CB_GETCURSEL, 0, 0);
    if (at < 0) return findAction("own", kRows[row].kind);
    return *reinterpret_cast<const Action *>(SendMessageW(list, CB_GETITEMDATA, static_cast<WPARAM>(at), 0));
}

void KeysPage::choose(int row) {
    const Action &action = selected(row);
    Binding &binding = model_.config.keys.*kRows[row].binding;
    if (action.id == binding.action) return;
    if (action.detail != Detail::None) return ask(row, action);
    binding = Binding{std::string(action.id), "", ""};
    store();
}

void KeysPage::ask(int row, const Action &action) {
    Binding binding = model_.config.keys.*kRows[row].binding;
    if (binding.action != action.id) binding = Binding{std::string(action.id), "", ""};
    Dictation dictation = model_.config.keys.dictation;
    const HWND window = dialog_;
    const bool given = askDetails(instance_, window, kRows[row].name, action, binding, dictation);
    if (!window || dialog_ != window) return;  // closed from the tray, or by the app's end, meanwhile
    if (!given) return fill();
    model_.config.keys.*kRows[row].binding = binding;
    model_.config.keys.dictation = dictation;
    store();
}

void KeysPage::store() {
    model_.configChanged();
    fill();
    changed_();
}

bool KeysPage::command(int id, int code) {
    if (id < IDC_KEYS || id >= IDC_KEYS_END) return false;
    if (id >= IDC_KEYACTION && id < IDC_KEYACTION + kCount) {
        const int row = id - IDC_KEYACTION;
        switch (code) {
            case CBN_DROPDOWN:
                open_ = row;
                ended_ &= ~(1u << row);
                break;
            case CBN_SELENDOK:
                ended_ |= 1u << row;
                break;
            case CBN_SELENDCANCEL:
                ended_ &= ~(1u << row);
                break;
            case CBN_CLOSEUP:
                // A dialog may come of it, and the list has yet to finish closing.
                PostMessageW(dialog_, kListClosed, static_cast<WPARAM>(row), 0);
                break;
            case CBN_SELCHANGE:
                if (open_ == row) break;  // moving in the open list
                // By a letter or the wheel: there may be more to come.
                waiting_ = row;
                SetTimer(dialog_, kChoiceTimer, kChoicePause, nullptr);
                break;
        }
        return true;
    }
    if (code != BN_CLICKED) return true;
    Keys &keys = model_.config.keys;
    if (id == IDC_SUGGESTED || id == IDC_OWNKEYS) {
        const Dictation dictation = keys.dictation;
        keys = id == IDC_SUGGESTED ? suggestedKeys() : Keys{};
        keys.dictation = dictation;
        store();
    } else if (id >= IDC_KEYMORE && id < IDC_KEYMORE + kCount) {
        const int row = id - IDC_KEYMORE;
        const Action &action = findAction((keys.*kRows[row].binding).action, kRows[row].kind);
        if (action.detail != Detail::None) ask(row, action);
    }
    return true;
}

bool KeysPage::message(UINT message, WPARAM wParam) {
    if (message == kSeen) {
        seen(static_cast<int>(wParam));
    } else if (message == kListClosed) {
        // Another list may be open by now, if a click on it closed this one.
        const int row = static_cast<int>(wParam);
        if (open_ == row) open_ = -1;
        const bool ended = (ended_ & 1u << row) != 0;
        ended_ &= ~(1u << row);
        if (ended) choose(row);
        else fill();
    } else if (message == WM_TIMER && wParam == kChoiceTimer) {
        KillTimer(dialog_, kChoiceTimer);
        if (const int row = std::exchange(waiting_, -1); row >= 0) choose(row);
    } else if (message == WM_TIMER && wParam == kLitTimer) {
        light(-1, kHint);
    } else {
        return false;
    }
    return true;
}

void KeysPage::seen(int key) {
    if (!watching_ || key < 0 || key >= kKeys) return;
    light(kRowOf[key], pressed_text(key));
    SetTimer(dialog_, kLitTimer, kLitFor, nullptr);
}

void KeysPage::light(int row, const std::wstring &hint) {
    if (row < 0) KillTimer(dialog_, kLitTimer);
    const int before = std::exchange(lit_, row);
    for (const int changed : {before, row})
        if (changed >= 0) InvalidateRect(GetDlgItem(dialog_, IDC_KEYNAME + changed), nullptr, TRUE);
    SetDlgItemTextW(dialog_, IDC_KEYHINT, hint.c_str());
}

HBRUSH KeysPage::colour(HWND control, HDC dc) const {
    if (lit_ < 0 || GetDlgCtrlID(control) != IDC_KEYNAME + lit_) return nullptr;
    SetTextColor(dc, GetSysColor(COLOR_HIGHLIGHTTEXT));
    SetBkColor(dc, GetSysColor(COLOR_HIGHLIGHT));
    return GetSysColorBrush(COLOR_HIGHLIGHT);
}

void KeysPage::closing() {
    const int row = std::exchange(waiting_, -1);
    if (row >= 0 && selected(row).detail == Detail::None) choose(row);
}

void KeysPage::closed() {
    watch(false);
    dialog_ = nullptr;
    lit_ = open_ = waiting_ = -1;
    ended_ = 0;
}

std::vector<std::pair<int, std::wstring>> KeysPage::buttonNames() {
    std::vector<std::pair<int, std::wstring>> names;
    for (int row = 0; row < kCount; row++)
        names.emplace_back(IDC_KEYMORE + row, std::wstring(kRows[row].name) + L" details");
    return names;
}

}  // namespace tl
