#include "app/binding_dialog.h"

#include <commctrl.h>
#include <shobjidl.h>

#include <algorithm>
#include <iterator>
#include <optional>

#include "app/labels.h"
#include "app/resource.h"
#include "core/text.h"
#include "tools/tool.h"

namespace tl {
namespace {

constexpr size_t kDictationBoxes = 3;  // that IDD_DICTATION has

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

std::wstring textOf(HWND control) {
    std::wstring text(static_cast<size_t>(GetWindowTextLengthW(control)) + 1, L'\0');
    text.resize(static_cast<size_t>(GetWindowTextW(control, text.data(), static_cast<int>(text.size()))));
    return text;
}

bool isDown(int key) { return GetKeyState(key) < 0; }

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
                for (const Tool *tool : allTools())
                    if (action.offers(*tool)) choices_.emplace_back(tool->hook->id, tool->app->name);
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
            else return FALSE;
            return TRUE;
        } catch (const std::exception &) {
            return FALSE;  // out of memory: this message is lost, the app stays up
        }
    }

    void listDictation() {
        choices_ = {{"attention", L"Go to the session that needs you"}, {"last", L"Go to the app used last"}};
        for (const bool inTerminal : {false, true})
            for (const Tool *tool : allTools()) {
                if (!ownDictation(*tool, inTerminal)) continue;
                if (!inTerminal) choices_.emplace_back(tool->hook->id, std::wstring(L"Go to ") + tool->app->name);
                if (places_.size() == kDictationBoxes) continue;
                places_.emplace_back(tool, inTerminal);
                shortcuts_.push_back(shortcutOf(dictation_, *tool, inTerminal));
            }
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
            std::wstring notes;
            for (size_t i = 0; i < places_.size(); i++) {
                const auto &[tool, inTerminal] = places_[i];
                SetWindowTextW(item(IDC_SHORTCUTNAME + static_cast<int>(i)),
                               inTerminal ? L"Terminal" : tool->app->name);
                const wchar_t *note = inTerminal ? tool->terminalNote : tool->app->dictationNote;
                if (note) notes += (notes.empty() ? L"" : L" ") + std::wstring(note);
            }
            for (size_t i = places_.size(); i < kDictationBoxes; i++)
                for (const int id : {IDC_SHORTCUTNAME, IDC_SHORTCUT})
                    ShowWindow(item(id + static_cast<int>(i)), SW_HIDE);
            SetWindowTextW(item(IDC_DICTATIONNOTE), notes.c_str());
            fillList(item(IDC_WHERE), choices_, dictation_.where);
        }
        if (action_.detail == Detail::Tool) fillList(item(IDC_TOOLCHOICE), choices_, binding_.value);
    }

    void command(int id, int code) {
        if (code == EN_CHANGE && id >= IDC_SHORTCUT && id < IDC_SHORTCUT + static_cast<int>(shortcuts_.size())) {
            // It takes the place of what was wrong before.
            SetWindowTextW(item(IDC_DETAILPROBLEM), action_.detail == Detail::Dictation
                                                        ? L""
                                                        : shortcut_warning(utf8(textOf(item(id)))).c_str());
        } else if (code == EN_CHANGE && id == IDC_TARGET) {
            SetWindowTextW(item(IDC_DETAILPROBLEM), L"");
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
        std::vector<std::string> texts;
        for (size_t i = 0; i < shortcuts_.size(); i++) {
            const int id = IDC_SHORTCUT + static_cast<int>(i);
            const std::string text = utf8(textOf(item(id)));
            const std::wstring problem = shortcut_problem(text, action_.detail == Detail::Dictation);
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
        if (action_.detail == Detail::Dictation) {
            for (size_t i = 0; i < places_.size(); i++)
                setShortcut(dictation_, std::string(places_[i].first->hook->id), places_[i].second, texts[i]);
            readList(item(IDC_WHERE), choices_, dictation_.where);
        }
        if (action_.detail == Detail::Tool) readList(item(IDC_TOOLCHOICE), choices_, binding_.value);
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
    std::vector<std::string> shortcuts_;                 // what the boxes start with, in their order
    std::vector<std::pair<const Tool *, bool>> places_;  // whose they are, and whether in a terminal, to dictate
    Choices choices_;                                    // what the drop-down list offers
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
