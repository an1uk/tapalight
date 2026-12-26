#include "app/keys_page.h"

#include <algorithm>
#include <iterator>

#include "app/binding_dialog.h"
#include "app/controls.h"
#include "app/labels.h"
#include "app/name_dialog.h"
#include "app/resource.h"
#include "app/window.h"

namespace tl {
namespace {

struct Row {
    Kind kind;
    const wchar_t *name;
};
// In the order of the picture's controls.
constexpr Row kRows[] = {{Kind::Key, L"Left key"},
                         {Kind::Key, L"Middle key"},
                         {Kind::Key, L"Right key"},
                         {Kind::Key, L"Dial press"},
                         {Kind::Turn, L"Dial turn"}};

// What a control is to do, in the same order. Each by its name: CodeQL cannot read a member that is reached through
// a pointer to it, and holds what comes of that to be unset.
template <typename AllKeys>
auto &bound(AllKeys &keys, int control) {
    switch (control) {
        case 0: return keys.left;
        case 1: return keys.middle;
        case 2: return keys.right;
        case 3: return keys.press;
        default: return keys.turn;
    }
}

constexpr int kCount = static_cast<int>(std::size(kRows));
static_assert(kCount == KeypadPicture::kControls);
constexpr int kRowOf[kKeys] = {2, 1, 0, 3, 4, 4};  // by control, in the keypad's own order

// The two drop-down lists, and for waiting_ the choices beside them.
enum List { kLayoutList, kOtherList, kLists, kChoices = kLists };
constexpr int kListIds[kLists] = {IDC_LAYOUT, IDC_KEYOTHER};

constexpr UINT_PTR kChoiceTimer = 2, kLitTimer = 3;
constexpr UINT kChoicePause = 600, kLitFor = 1000;  // milliseconds
constexpr const wchar_t *kHint = L"Press a key to find it here. One that still sends its own key is not shown.";
constexpr const wchar_t *kElse = L"Something else", *kCustom = L"Custom";

// Whether it can do nothing until the user has said more. Dictation works as each tool has it.
bool mustAsk(const Action &action) { return action.detail != Detail::None && action.detail != Detail::Dictation; }

bool arrowDown() {
    return std::ranges::any_of(std::initializer_list<int>{VK_UP, VK_DOWN, VK_LEFT, VK_RIGHT},
                               [](int key) { return GetKeyState(key) < 0; });
}

}  // namespace

KeysPage::KeysPage(HINSTANCE instance, Model &model, std::function<void()> changed)
    : instance_(instance), model_(model), changed_(std::move(changed)) {}

void KeysPage::registerClasses(HINSTANCE instance) { KeypadPicture::registerClass(instance); }

void KeysPage::build(HWND dialog) {
    dialog_ = dialog;
    picture_.build(instance_, GetDlgItem(dialog_, IDC_PICTURE));
    // The arrow keys then open a list instead of choosing, and doing, each thing on the way.
    for (const int id : kListIds) SendDlgItemMessageW(dialog_, id, CB_SETEXTENDEDUI, TRUE, 0);
    SetDlgItemTextW(dialog_, IDC_KEYHINT, kHint);
    // With every control still its own, the layout most used is offered first. Nothing is changed by that.
    offering_ = currentLayout(model_.config) == findLayout("own")->name && model_.config.savedLayouts.empty();
    fill();
}

const Action &KeysPage::action(int control) const {
    return findAction(bound(model_.config.keys, control).action, kRows[control].kind);
}

bool KeysPage::inFront() const {
    return (GetWindowLongPtrW(GetDlgItem(dialog_, IDC_PICTURE), GWL_STYLE) & WS_VISIBLE) != 0;
}

bool KeysPage::shows(int id) const {
    if (id == IDC_OFFER || id == IDC_USELAYOUT || id == IDC_CHOOSEOWN) return offering_;
    if (id == IDC_PICTURE || id == IDC_KEYNOTE) return true;
    if (offering_) return false;
    if (id >= IDC_KEYCHOICE && id < IDC_KEYCHOICE + KEY_CHOICES) return id - IDC_KEYCHOICE < std::ssize(places_);
    return true;
}

void KeysPage::fill() {
    if (!dialog_) return;
    KillTimer(dialog_, kChoiceTimer);
    waiting_ = -1;
    pending_ = nullptr;
    const Keys &keys = model_.config.keys;
    const Row &row = kRows[selected_];
    const Action &now = action(selected_);
    const auto item = [this](int id) { return GetDlgItem(dialog_, id); };
    // The keyboard goes on from the picture if what it was at is about to go.
    const auto leave = [this](HWND control) {
        if (GetFocus() == control)
            SendMessageW(dialog_, WM_NEXTDLGCTL, reinterpret_cast<WPARAM>(picture_.cap(selected_)), TRUE);
    };
    const auto moveTo = [&](int id, int x, int y) {
        RECT wanted{x, y, 0, 0}, is{};
        MapDialogRect(dialog_, &wanted);
        GetWindowRect(item(id), &is);
        MapWindowPoints(nullptr, dialog_, reinterpret_cast<POINT *>(&is), 2);
        if (is.left != wanted.left || is.top != wanted.top)
            SetWindowPos(item(id), nullptr, wanted.left, wanted.top, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    };

    // What such a control is mostly used for, then its own function, then all the rest.
    places_.clear();
    for (const Action *offered : allActions())
        if (offered->kind == row.kind && offered->common) places_.push_back(offered);
    std::ranges::sort(places_, {}, &Action::common);
    if (places_.size() > KEY_CHOICES - 2) places_.resize(KEY_CHOICES - 2);
    places_.push_back(&findAction("own", row.kind));
    const bool listed = std::ranges::find(places_, &now) != places_.end();
    places_.push_back(nullptr);
    // In two columns, each read downwards, and the last under both: it has a list beside it.
    const int last = static_cast<int>(places_.size()) - 1, down = (last + 1) / 2;
    const int lastTop = KEY_CHOICE_TOP + down * KEY_CHOICE_STEP;
    HWND inForce = nullptr;
    for (int place = 0; place < KEY_CHOICES; place++) {
        const HWND choice = item(IDC_KEYCHOICE + place);
        const Action *offered = place <= last ? places_[static_cast<size_t>(place)] : nullptr;
        const bool chosen = place > last ? false : offered ? offered == &now && !other_ : !listed || other_;
        SendMessageW(choice, BM_SETCHECK, chosen ? BST_CHECKED : BST_UNCHECKED, 0);
        if (chosen) inForce = choice;
        setText(choice, place > last ? L"" : offered ? offered->name : kElse);
        if (place > last) continue;
        RECT wanted{KEY_CHOICE_LEFT + (offered ? place / down * KEY_CHOICE_ACROSS : 0),
                    offered ? KEY_CHOICE_TOP + place % down * KEY_CHOICE_STEP : lastTop, 0, 0}, is{};
        wanted.right = wanted.left + (offered ? KEY_CHOICE_WIDTH : KEY_ELSE_WIDTH);
        wanted.bottom = wanted.top + KEY_CHOICE_STEP;
        MapDialogRect(dialog_, &wanted);
        GetWindowRect(choice, &is);
        MapWindowPoints(nullptr, dialog_, reinterpret_cast<POINT *>(&is), 2);
        if (!EqualRect(&is, &wanted))
            SetWindowPos(choice, nullptr, wanted.left, wanted.top, wanted.right - wanted.left, wanted.bottom - wanted.top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
    }
    // The keyboard stays with what is being set. Windows gives the focus back to where it was each time the window
    // returns to the front, and a choice that gets it, unless it is the one in force, says that it was clicked; a
    // control of the picture that gets it is the one to set.
    if (const HWND at = GetFocus(); at && !offering_) {
        const int id = GetDlgCtrlID(at);
        const bool choice = GetParent(at) == dialog_ && id >= IDC_KEYCHOICE && id < IDC_KEYCHOICE + KEY_CHOICES;
        const bool cap = GetParent(at) == item(IDC_PICTURE) && KeypadPicture::controlOf(id) >= 0;
        const HWND to = choice ? inForce : cap ? picture_.cap(selected_) : at;
        if (to && to != at) SendMessageW(dialog_, WM_NEXTDLGCTL, reinterpret_cast<WPARAM>(to), TRUE);
    }
    moveTo(IDC_KEYOTHER, KEY_OTHER_LEFT, lastTop - 1);
    moveTo(IDC_KEYMORE, KEY_MORE_LEFT, lastTop - 2);
    moveTo(IDC_KEYWARNING, KEY_WARNING_LEFT, lastTop + KEY_CHOICE_STEP + 2);

    if (const HWND list = item(IDC_KEYOTHER); open_ != kOtherList) {
        if (otherKind_ != static_cast<int>(row.kind)) {
            otherKind_ = static_cast<int>(row.kind);
            SendMessageW(list, CB_RESETCONTENT, 0, 0);
            for (const Action *offered : allActions()) {
                if (offered->kind != row.kind || std::ranges::find(places_, offered) != places_.end()) continue;
                const LRESULT at =
                    SendMessageW(list, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(action_text(*offered).c_str()));
                if (at >= 0)
                    SendMessageW(list, CB_SETITEMDATA, static_cast<WPARAM>(at), reinterpret_cast<LPARAM>(offered));
            }
        }
        const Binding &binding = bound(keys, selected_);
        const LRESULT count = SendMessageW(list, CB_GETCOUNT, 0, 0);
        LRESULT chosen = -1;
        for (LRESULT at = 0; at < count; at++) {
            const WPARAM index = static_cast<WPARAM>(at);
            const auto *offered = reinterpret_cast<const Action *>(SendMessageW(list, CB_GETITEMDATA, index, 0));
            if (offered->detail == Detail::Tool) {  // only the one chosen says for which app
                const std::wstring text = offered == &now ? chosen_text(now, binding) : action_text(*offered);
                SendMessageW(list, CB_DELETESTRING, index, 0);
                SendMessageW(list, CB_INSERTSTRING, index, reinterpret_cast<LPARAM>(text.c_str()));
                SendMessageW(list, CB_SETITEMDATA, index, reinterpret_cast<LPARAM>(offered));
            }
            if (offered == &now) chosen = at;
        }
        if (SendMessageW(list, CB_GETCURSEL, 0, 0) != chosen)
            SendMessageW(list, CB_SETCURSEL, static_cast<WPARAM>(chosen), 0);
    }
    if (const HWND more = item(IDC_KEYMORE); (IsWindowEnabled(more) != FALSE) != (now.detail != Detail::None)) {
        if (now.detail == Detail::None) leave(more);  // a disabled control that keeps the focus leaves the keyboard nowhere
        EnableWindow(more, now.detail != Detail::None);
    }
    setText(item(IDC_KEYTITLE), row.name);

    std::wstring warnings;
    for (int control = 0; control < kCount; control++)
        if (const wchar_t *warning = action(control).warning; *warning && warnings.find(warning) == std::wstring::npos)
            warnings += (warnings.empty() ? L"" : L" ") + std::wstring(warning);
    const Layout *layout = layoutOf(keys);
    if (layout && layout->id == "multi")
        warnings = L"Each chat key shows its own status. The dial shows the other chats. "
                   L"Right-click the tray icon to pin a chat to a key.";
    setText(item(IDC_KEYWARNING), warnings);

    // The layouts by name, and one more only while the keys are none of them.
    if (const HWND list = item(IDC_LAYOUT); open_ != kLayoutList) {
        auto names = layoutNames(model_.config);
        auto active = currentLayout(model_.config);
        if (active.empty()) names.push_back(active = kCustom);
        if (names != layoutRows_) {
            layoutRows_ = std::move(names);
            SendMessageW(list, CB_RESETCONTENT, 0, 0);
            for (const auto &name : layoutRows_) SendMessageW(list, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(name.c_str()));
        }
        const LRESULT chosen = std::ranges::find(layoutRows_, active) - layoutRows_.begin();
        if (SendMessageW(list, CB_GETCURSEL, 0, 0) != chosen)
            SendMessageW(list, CB_SETCURSEL, static_cast<WPARAM>(chosen), 0);
    }

    showKeypad();

    if (!inFront()) return;
    for (HWND child = GetWindow(dialog_, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
        const int id = GetDlgCtrlID(child);
        if (id < IDC_KEYS || id >= IDC_KEYS_END) continue;
        const bool wanted = shows(id), seen = (GetWindowLongPtrW(child, GWL_STYLE) & WS_VISIBLE) != 0;
        if (wanted == seen) continue;
        if (!wanted) leave(child);
        ShowWindow(child, wanted ? SW_SHOWNA : SW_HIDE);
    }
}

// The picture: what is in force, or what is offered.
void KeysPage::showKeypad() {
    KeypadPicture::Shown shown;
    const Keys &pictured = offering_ ? layouts().front().keys : model_.config.keys;
    for (int control = 0; control < kCount; control++) {
        const Binding &binding = bound(pictured, control);
        const Action &does = findAction(binding.action, kRows[control].kind);
        const auto at = static_cast<size_t>(control);
        shown.words[at] = cap_text(does, binding);
        shown.names[at] = cap_name(kRows[control].name, does, binding) + (offering_ ? L" (offered, not on yet)" : L"");
    }
    shown.chosen = offering_ ? -1 : selected_;
    shown.lit = lit_;
    shown.preview = offering_;
    picture_.show(shown);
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

void KeysPage::select(int control) {
    if (offering_ || control == selected_ || control < 0 || control >= kCount) return;
    takeWaiting(false);
    selected_ = control;
    other_ = false;
    fill();
}

// One of the choices was clicked, or the arrow keys came to it.
void KeysPage::clicked(int place) {
    if (place < 0 || place >= std::ssize(places_)) return;
    const Action *chosen = places_[static_cast<size_t>(place)];
    const bool onTheWay = arrowDown();  // there may be more to come
    KillTimer(dialog_, kChoiceTimer);
    waiting_ = -1;
    pending_ = nullptr;
    if (!chosen) {
        other_ = true;
        fill();
        if (onTheWay) return;
        const HWND list = GetDlgItem(dialog_, IDC_KEYOTHER);
        SendMessageW(dialog_, WM_NEXTDLGCTL, reinterpret_cast<WPARAM>(list), TRUE);
        SendMessageW(list, CB_SHOWDROPDOWN, TRUE, 0);
        return;
    }
    other_ = false;
    if (onTheWay) {
        waiting_ = kChoices;
        pending_ = chosen;
        SetTimer(dialog_, kChoiceTimer, kChoicePause, nullptr);
        return;
    }
    choose(*chosen);
}

void KeysPage::choose(const Action &chosen) {
    Binding &binding = bound(model_.config.keys, selected_);
    if (chosen.id != binding.action && mustAsk(chosen)) return ask(selected_, chosen);
    other_ = false;
    if (chosen.id == binding.action) return fill();
    binding = Binding{std::string(chosen.id), "", ""};
    store();
}

// What is marked in a list is taken.
void KeysPage::chooseFrom(int list) {
    const HWND box = GetDlgItem(dialog_, kListIds[list]);
    const LRESULT at = SendMessageW(box, CB_GETCURSEL, 0, 0);
    if (at < 0) return fill();
    if (list == kOtherList)
        return choose(*reinterpret_cast<const Action *>(SendMessageW(box, CB_GETITEMDATA, static_cast<WPARAM>(at), 0)));
    if (static_cast<size_t>(at) >= layoutRows_.size()) return fill();
    use(layoutRows_[static_cast<size_t>(at)]);
}

void KeysPage::ask(int control, const Action &wanted) {
    Binding binding = bound(model_.config.keys, control);
    if (binding.action != wanted.id) binding = Binding{std::string(wanted.id), "", ""};
    Dictation dictation = model_.config.keys.dictation;
    const HWND window = dialog_;
    asking_ = true;
    const bool given = askDetails(instance_, window, kRows[control].name, wanted, binding, dictation);
    if (!window || dialog_ != window) return;  // closed from the tray, or by the app's end, meanwhile
    asking_ = false;
    other_ = false;
    if (!given) return fill();
    bound(model_.config.keys, control) = binding;
    model_.config.keys.dictation = dictation;
    store();
}

// A whole layout. How to dictate is not a layout's to say.
void KeysPage::use(const std::wstring &name) {
    if (currentLayout(model_.config) == name || !useLayout(model_.config, name)) return fill();
    other_ = false;
    store();
}

void KeysPage::layoutChanged() {
    if (!dialog_) return;
    offering_ = other_ = false;
    fill();
}

void KeysPage::saveAs() {
    takeWaiting(false);
    const HWND window = dialog_;
    asking_ = true;
    const auto name = askName(instance_, window, model_.config.selectedLayout, &model_.config);
    if (!window || dialog_ != window) return;
    asking_ = false;
    if (name && saveLayout(model_.config, *name)) store();
}

void KeysPage::store() {
    model_.configChanged();
    fill();
    changed_();
}

void KeysPage::takeWaiting(bool mayAsk) {
    KillTimer(dialog_, kChoiceTimer);
    const int waiting = std::exchange(waiting_, -1);
    const Action *chosen = std::exchange(pending_, nullptr);
    if (waiting < 0) return;
    if (waiting == kOtherList) {
        const HWND box = GetDlgItem(dialog_, IDC_KEYOTHER);
        const LRESULT at = SendMessageW(box, CB_GETCURSEL, 0, 0);
        chosen = at < 0 ? nullptr
                        : reinterpret_cast<const Action *>(SendMessageW(box, CB_GETITEMDATA, static_cast<WPARAM>(at), 0));
    }
    if (waiting == kLayoutList) return chooseFrom(waiting);
    if (chosen && (mayAsk || !mustAsk(*chosen))) choose(*chosen);
    else fill();
}

bool KeysPage::command(int id, int code) {
    if (id < IDC_KEYS || id >= IDC_KEYS_END) return false;
    for (int list = 0; list < kLists; list++) {
        if (id != kListIds[list]) continue;
        switch (code) {
            case CBN_DROPDOWN:
                open_ = list;
                ended_ &= ~(1u << list);
                break;
            case CBN_SELENDOK:
                ended_ |= 1u << list;
                break;
            case CBN_SELENDCANCEL:
                ended_ &= ~(1u << list);
                break;
            case CBN_CLOSEUP:
                // A dialog may come of it, and the list has yet to finish closing.
                PostMessageW(dialog_, kListClosed, static_cast<WPARAM>(list), 0);
                break;
            case CBN_SELCHANGE:
                if (open_ == list) break;  // moving in the open list
                // By a letter or the wheel: there may be more to come.
                waiting_ = list;
                pending_ = nullptr;
                SetTimer(dialog_, kChoiceTimer, kChoicePause, nullptr);
                break;
        }
        return true;
    }
    if (const int control = KeypadPicture::controlOf(id); control >= 0) {
        if (code == BN_CLICKED || code == BN_SETFOCUS) select(control);
        return true;
    }
    if (code != BN_CLICKED) return true;
    if (id >= IDC_KEYCHOICE && id < IDC_KEYCHOICE + KEY_CHOICES) {
        clicked(id - IDC_KEYCHOICE);
    } else if (id == IDC_KEYMORE) {
        if (const Action &now = action(selected_); now.detail != Detail::None) ask(selected_, now);
    } else if (id == IDC_SAVELAYOUT) {
        saveAs();
    } else if (id == IDC_USELAYOUT || id == IDC_CHOOSEOWN) {
        if (!offering_) return true;
        offering_ = false;
        if (id == IDC_USELAYOUT) use(layouts().front().name);
        else fill();
    }
    return true;
}

bool KeysPage::message(UINT message, WPARAM wParam) {
    if (message == kSeen) {
        seen(static_cast<int>(wParam));
    } else if (message == kListClosed) {
        // Another list may be open by now, if a click on it closed this one.
        const int list = static_cast<int>(wParam);
        if (open_ == list) open_ = -1;
        const bool ended = (ended_ & 1u << list) != 0;
        ended_ &= ~(1u << list);
        if (ended) return chooseFrom(list), true;
        other_ = false;
        fill();
    } else if (message == WM_TIMER && wParam == kChoiceTimer) {
        takeWaiting(true);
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
    // It is also the one to set now, unless the user is in the middle of something.
    if (!asking_ && open_ < 0 && waiting_ < 0) select(kRowOf[key]);
}

void KeysPage::light(int control, const std::wstring &hint) {
    if (control < 0) KillTimer(dialog_, kLitTimer);
    lit_ = control;
    SetDlgItemTextW(dialog_, IDC_KEYHINT, hint.c_str());
    showKeypad();  // not all of the page: a list may be open, or a choice waiting
}

void KeysPage::closing() { takeWaiting(false); }

void KeysPage::closed() {
    watch(false);
    dialog_ = nullptr;
    lit_ = open_ = waiting_ = otherKind_ = -1;
    selected_ = 0;
    ended_ = 0;
    pending_ = nullptr;
    places_.clear();
    offering_ = asking_ = other_ = false;
    layoutRows_.clear();
}

std::vector<std::pair<int, std::wstring>> KeysPage::buttonNames() { return {{IDC_KEYOTHER, kElse}}; }

}  // namespace tl
