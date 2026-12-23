#include "app/binding_dialog.h"

#include <commctrl.h>
#include <shobjidl.h>

#include <algorithm>
#include <array>
#include <iterator>
#include <optional>

#include "app/controls.h"
#include "app/labels.h"
#include "app/resource.h"
#include "app/theme.h"
#include "core/text.h"
#include "tools/tool.h"

namespace tl {
namespace {

// The value and the text of each thing in a drop-down list.
using Choices = std::vector<std::pair<std::string, std::wstring>>;

void fillList(HWND list, const Choices &choices, const std::string &chosen) {
    for (const auto &[value, text] : choices) {
        const LRESULT at = SendMessageW(list, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(text.c_str()));
        if (value == chosen) SendMessageW(list, CB_SETCURSEL, static_cast<WPARAM>(at), 0);
    }
}

// Leaves value as it is if nothing is chosen: it may be of a tool this version does not know.
void readList(HWND list, const Choices &choices, std::string &value) {
    const LRESULT at = SendMessageW(list, CB_GETCURSEL, 0, 0);
    if (at >= 0 && at < std::ssize(choices)) value = choices[static_cast<size_t>(at)].first;
}

// Those that fit, by the name they are to be listed under.
Choices toolsByName(bool (*fits)(const Tool &), std::wstring (*name)(const Tool &)) {
    std::vector<std::pair<bool, std::wstring>> names;
    std::vector<std::string> ids;
    for (const Tool *tool : allTools())
        if (fits(*tool)) {
            names.emplace_back(false, name(*tool));
            ids.emplace_back(tool->hook->id);
        }
    Choices choices;
    for (const size_t i : listed_order(names)) choices.emplace_back(ids[i], names[i].second);
    return choices;
}

bool isDown(int key) { return GetKeyState(key) < 0; }

uint16_t scanCodeOf(uint16_t key) { return static_cast<uint16_t>(MapVirtualKeyW(key, MAPVK_VK_TO_VSC_EX)); }

// The key of a WM_KEYDOWN or WM_KEYUP, with the side of a modifier.
uint16_t keyOf(WPARAM key, LPARAM details) {
    const bool extended = (details & 1 << 24) != 0;
    if (key == VK_CONTROL) return extended ? VK_RCONTROL : VK_LCONTROL;
    if (key == VK_MENU) return extended ? VK_RMENU : VK_LMENU;
    if (key == VK_SHIFT)
        return MapVirtualKeyW(details >> 16 & 0xFF, MAPVK_VSC_TO_VK_EX) == VK_RSHIFT ? VK_RSHIFT : VK_LSHIFT;
    return static_cast<uint16_t>(key);
}

// Asks Windows' own dialog. Nothing if the user cancelled.
std::optional<std::wstring> pick(HWND owner, bool folder) {
    IFileOpenDialog *dialog = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_IFileOpenDialog,
                                reinterpret_cast<void **>(&dialog))))
        return std::nullopt;
    std::optional<std::wstring> chosen;
    IShellItem *item = nullptr;
    PWSTR path = nullptr;
    // A shortcut file is opened as it is: it may hold more than the program's name.
    if (SUCCEEDED(dialog->SetOptions(static_cast<FILEOPENDIALOGOPTIONS>(
            FOS_FORCEFILESYSTEM | (folder ? FOS_PICKFOLDERS : FOS_FILEMUSTEXIST | FOS_NODEREFERENCELINKS)))) &&
        SUCCEEDED(dialog->Show(owner)) && SUCCEEDED(dialog->GetResult(&item))) {
        if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) chosen = path;
        CoTaskMemFree(path);
        item->Release();
    }
    dialog->Release();
    return chosen;
}

class DetailsDialog {
public:
    DetailsDialog(const wchar_t *control, const Action &action, Binding &binding, Dictation &dictation)
        : control_(control), action_(action), binding_(binding), dictation_(dictation) {
        switch (action.detail) {
            case Detail::Shortcut: shortcuts_ = {binding.value}; break;
            case Detail::TwoShortcuts: shortcuts_ = {binding.value, binding.value2}; break;
            case Detail::Dictation: listDictation(); break;
            case Detail::Tool:
                choices_ = toolsByName(action.offers, app_name);
                if (binding.value.empty() && !choices_.empty()) binding.value = choices_.front().first;
                break;
            case Detail::None: case Detail::Target: break;
        }
    }

    bool ask(HINSTANCE instance, HWND owner) {
        const int which = action_.detail == Detail::Shortcut       ? IDD_SHORTCUT
                          : action_.detail == Detail::TwoShortcuts ? IDD_TWOSHORTCUTS
                          : action_.detail == Detail::Dictation    ? IDD_DICTATION
                          : action_.detail == Detail::Tool         ? IDD_TOOL
                                                                   : IDD_TARGET;
        return DialogBoxParamW(instance, MAKEINTRESOURCEW(which), owner, proc, reinterpret_cast<LPARAM>(this)) == IDOK;
    }

private:
    // A shortcut that dictates to a tool, in its app or in a terminal, as it is in its box.
    struct Place {
        const Tool *tool;
        bool inTerminal;
        std::wstring text;
    };

    static INT_PTR CALLBACK proc(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam) {
        if (message == WM_INITDIALOG) {
            SetWindowLongPtrW(dialog, DWLP_USER, lParam);
            reinterpret_cast<DetailsDialog *>(lParam)->dialog_ = dialog;
        }
        auto *self = reinterpret_cast<DetailsDialog *>(GetWindowLongPtrW(dialog, DWLP_USER));
        if (!self) return FALSE;
        try {
            if (message == WM_INITDIALOG) self->build();
            else if (message == WM_COMMAND) self->command(LOWORD(wParam), HIWORD(wParam));
            else return themeDialogMessage(dialog, message, wParam, lParam);
            return TRUE;
        } catch (const std::exception &) {
            return FALSE;  // out of memory: this message is lost, the app stays up
        }
    }

    // The tool whose shortcut that is: tools that share an app show, and change, the same one.
    static const Tool *owner(const Tool &tool, bool inTerminal) {
        return !inTerminal ? dictationOwner(tool) : tool.terminalDictation ? &tool : nullptr;
    }

    void listDictation() {
        const auto inApp = [](const Tool &tool) { return ownDictation(tool, false) != nullptr; };
        const auto anywhere = [](const Tool &tool) { return ownDictation(tool, false) || ownDictation(tool, true); };
        choices_ = {{"attention", L"Go to the session that needs you"}, {"last", L"Go to the app used last"}};
        for (const auto &[id, name] : toolsByName(inApp, app_name)) choices_.emplace_back(id, L"Go to " + name);
        tools_ = toolsByName(anywhere, [](const Tool &tool) { return std::wstring(tool.name); });
        for (const bool inTerminal : {false, true})
            for (const auto &[id, name] : tools_)
                if (const Tool *tool = findTool(id); owner(*tool, inTerminal) == tool)
                    places_.push_back({tool, inTerminal, shown_text(shortcutOf(dictation_, *tool, inTerminal))});
        shortcuts_.resize(shown_.size());
    }

    // Keeps what the boxes hold for the tool they are of. It is looked at when OK is pressed.
    void keepShown() {
        for (size_t i = 0; i < shown_.size(); i++)
            if (shown_[i]) shown_[i]->text = textOf(item(IDC_SHORTCUT + static_cast<int>(i)));
    }

    // Puts the shortcuts and the notes of that tool in the boxes, from the first one on.
    void showTool(std::string_view id) {
        keepShown();
        shown_.fill(nullptr);
        std::wstring notes;
        size_t used = 0;
        const Tool *tool = findTool(id);
        for (Place &place : places_) {
            if (!tool || place.tool != owner(*tool, place.inTerminal)) continue;
            shown_[used++] = &place;
            const wchar_t *note = place.inTerminal ? place.tool->terminalNote : place.tool->app->dictationNote;
            if (note) notes += (notes.empty() ? L"" : L" ") + std::wstring(note);
        }
        for (size_t i = 0; i < shown_.size(); i++) {
            const int at = static_cast<int>(i);
            const HWND name = item(IDC_SHORTCUTNAME + at), box = item(IDC_SHORTCUT + at);
            const Place *place = shown_[i];
            SetWindowTextW(name, place ? place->inTerminal ? L"In a terminal" : L"In its app" : L"");
            SetWindowTextW(box, place ? place->text.c_str() : L"");
            for (const HWND control : {name, box}) ShowWindow(control, place ? SW_SHOWNA : SW_HIDE);
        }
        SetWindowTextW(item(IDC_DICTATIONNOTE), notes.c_str());
    }

    HWND item(int id) const { return GetDlgItem(dialog_, id); }

    void build() {
        SetWindowTextW(dialog_, (std::wstring(control_) + L": " + action_.name).c_str());
        for (size_t i = 0; i < shortcuts_.size(); i++) {
            const HWND box = item(IDC_SHORTCUT + static_cast<int>(i));
            SendMessageW(box, EM_SETLIMITTEXT, 100, 0);
            SendMessageW(box, EM_SETREADONLY, TRUE, 0);
            SetWindowTextW(box, shown_text(shortcuts_[i]).c_str());
            SetWindowSubclass(box, recording, 0, reinterpret_cast<DWORD_PTR>(this));
        }
        if (action_.detail == Detail::Target) {
            SendMessageW(item(IDC_TARGET), EM_SETLIMITTEXT, kLongestText, 0);
            SetWindowTextW(item(IDC_TARGET), shown_text(binding_.value).c_str());
        }
        if (action_.detail == Detail::Dictation) {
            const std::string first = tools_.empty() ? "" : tools_.front().first;
            fillList(item(IDC_TOOLCHOICE), tools_, first);
            showTool(first);
            fillList(item(IDC_WHERE), choices_, dictation_.where);
        }
        if (action_.detail == Detail::Tool) fillList(item(IDC_TOOLCHOICE), choices_, binding_.value);
        followTheme(dialog_);
    }

    void command(int id, int code) {
        if (code == EN_CHANGE && id >= IDC_SHORTCUT && id < IDC_SHORTCUT + static_cast<int>(shortcuts_.size())) {
            // It takes the place of what was wrong before.
            SetWindowTextW(item(IDC_DETAILPROBLEM), action_.detail == Detail::Dictation
                                                        ? L""
                                                        : shortcut_warning(utf8(textOf(item(id)))).c_str());
        } else if (code == EN_CHANGE && id == IDC_TARGET) {
            SetWindowTextW(item(IDC_DETAILPROBLEM), L"");
        } else if (code == CBN_SELCHANGE && id == IDC_TOOLCHOICE && action_.detail == Detail::Dictation) {
            std::string tool;
            readList(item(id), tools_, tool);
            showTool(tool);
        } else if (code != BN_CLICKED) {
            return;
        } else if (id == IDCANCEL) {
            EndDialog(dialog_, IDCANCEL);
        } else if (id == IDOK) {
            if (take()) EndDialog(dialog_, IDOK);
        } else if (id == IDC_TYPE) {
            typing_ = IsDlgButtonChecked(dialog_, IDC_TYPE) == BST_CHECKED;
            for (size_t i = 0; i < shortcuts_.size(); i++)
                SendMessageW(item(IDC_SHORTCUT + static_cast<int>(i)), EM_SETREADONLY, !typing_, 0);
        } else if (id == IDC_PICKFILE || id == IDC_PICKFOLDER) {
            const auto chosen = pick(dialog_, id == IDC_PICKFOLDER);
            if (chosen) SetWindowTextW(item(IDC_TARGET), chosen->c_str());  // no harm if it was closed meanwhile
        }
    }

    bool refuse(int id, const std::wstring &why) {
        const HWND problem = item(IDC_DETAILPROBLEM);
        SetWindowTextW(problem, why.c_str());
        NotifyWinEvent(EVENT_SYSTEM_ALERT, problem, OBJID_CLIENT, CHILDID_SELF);  // screen readers say it
        SendMessageW(dialog_, WM_NEXTDLGCTL, reinterpret_cast<WPARAM>(item(id)), TRUE);
        return false;
    }

    // Takes what the dialog holds, if all of it can be used.
    bool take() {
        if (action_.detail == Detail::Dictation) return takeDictation();
        std::vector<std::string> texts;
        for (size_t i = 0; i < shortcuts_.size(); i++) {
            const int id = IDC_SHORTCUT + static_cast<int>(i);
            const std::string text = utf8(textOf(item(id)));
            const std::wstring problem = shortcut_problem(text, false);
            if (!problem.empty()) return refuse(id, problem);
            texts.push_back(chordText(*parseChord(text)));
        }
        if (action_.detail == Detail::Shortcut || action_.detail == Detail::TwoShortcuts) binding_.value = texts[0];
        if (action_.detail == Detail::TwoShortcuts) binding_.value2 = texts[1];
        if (action_.detail == Detail::Target) {
            const std::string target = typed_target(textOf(item(IDC_TARGET)));
            const std::wstring problem = target_problem(target);
            if (!problem.empty()) return refuse(IDC_TARGET, problem);
            binding_.value = target;
        }
        if (action_.detail == Detail::Tool) readList(item(IDC_TOOLCHOICE), choices_, binding_.value);
        return true;
    }

    // Those of every tool, or none. One that cannot be used is shown, with its tool.
    bool takeDictation() {
        keepShown();
        for (const Place &place : places_) {
            const std::string text = utf8(place.text);
            std::wstring problem = shortcut_problem(text, true);
            if (problem.empty() && !place.inTerminal && place.tool->app->realKeyOnly)
                problem = real_key_problem(text, scanCodeOf);
            if (problem.empty()) continue;
            const auto of = std::ranges::find(tools_, place.tool->hook->id, &Choices::value_type::first);
            SendMessageW(item(IDC_TOOLCHOICE), CB_SETCURSEL, static_cast<WPARAM>(of - tools_.begin()), 0);
            showTool(place.tool->hook->id);
            const auto box = std::ranges::find(shown_, &place) - shown_.begin();
            return refuse(IDC_SHORTCUT + static_cast<int>(box), problem);
        }
        for (const Place &place : places_)
            setShortcut(dictation_, std::string(place.tool->hook->id), place.inTerminal,
                        chordText(*parseChord(utf8(place.text))));
        readList(item(IDC_WHERE), choices_, dictation_.where);
        return true;
    }

    // Shows what is pressed in a box, unless its text is being typed.
    static LRESULT CALLBACK recording(HWND box, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR id,
                                      DWORD_PTR data) {
        if (message == WM_NCDESTROY) RemoveWindowSubclass(box, recording, id);
        auto *self = reinterpret_cast<DetailsDialog *>(data);
        try {
            if (!self->typing_ && self->record(box, message, wParam, lParam)) return 0;
        } catch (const std::exception &) {
            return 0;  // out of memory: this key is lost
        }
        const LRESULT result = DefSubclassProc(box, message, wParam, lParam);
        if (message != WM_GETDLGCODE || self->typing_ || !lParam) return result;
        // Tab, Shift+Tab and Esc still do in the dialog what they do in any other.
        const WPARAM key = reinterpret_cast<const MSG *>(lParam)->wParam;
        const bool dialogs = (key == VK_TAB || key == VK_ESCAPE) && !isDown(VK_CONTROL) && !isDown(VK_MENU) &&
                             !isDown(VK_LWIN) && !isDown(VK_RWIN);
        return dialogs ? result : result | DLGC_WANTMESSAGE;
    }

    // True if the message was a key's, and so has been dealt with.
    bool record(HWND box, UINT message, WPARAM wParam, LPARAM lParam) {
        switch (message) {
            case WM_KEYDOWN:
            case WM_SYSKEYDOWN: {
                if (!recorder_.unfinished()) before_ = textOf(box);
                const std::string text = chordText(recorder_.down(keyOf(wParam, lParam)));
                if (!text.empty()) SetWindowTextW(box, wide(text).c_str());
                return true;
            }
            case WM_KEYUP:
            case WM_SYSKEYUP:
                recorder_.up(keyOf(wParam, lParam));
                return true;
            case WM_CHAR:
            case WM_SYSCHAR:
            case WM_DEADCHAR:
            case WM_SYSDEADCHAR:
                return true;
            case WM_KILLFOCUS:
                // The modifier was on its way to Alt+Tab, Shift+Tab or the like.
                if (recorder_.unfinished()) SetWindowTextW(box, before_.c_str());
                recorder_.reset();
                return false;
        }
        return false;
    }

    const wchar_t *control_;
    const Action &action_;
    Binding &binding_;
    Dictation &dictation_;
    std::vector<std::string> shortcuts_;  // what the boxes start with, in their order
    Choices choices_;                     // what the drop-down list offers; to dictate, the one of where to go
    Choices tools_;                       // to dictate: the tools that can be, and all of their shortcuts
    std::vector<Place> places_;
    std::array<Place *, 2> shown_{};      // those in the boxes now, or nullptr
    HWND dialog_ = nullptr;
    bool typing_ = false;
    ChordRecorder recorder_;
    std::wstring before_;  // what the box held before the keys now being pressed
};

}  // namespace

bool askDetails(HINSTANCE instance, HWND owner, const wchar_t *control, const Action &action, Binding &binding,
                Dictation &dictation) {
    return DetailsDialog(control, action, binding, dictation).ask(instance, owner);
}

}  // namespace tl
