#include "app/name_dialog.h"

#include "app/controls.h"
#include "app/resource.h"
#include "app/theme.h"

namespace tl {
namespace {

struct Prompt {
    std::wstring name;
    const Config *config;

    bool update(HWND dialog) {
        name = cleanName(textOf(GetDlgItem(dialog, IDC_NAMEINPUT)));
        const bool replace = config && config->savedLayouts.contains(name);
        const bool full = config && !replace && config->savedLayouts.size() >= kMaxLayouts;
        const bool valid = !config || (validLayoutName(name) && !full);
        const wchar_t *help = !config ? L"Leave blank to show the folder again. Nicknames last for this run only."
                            : replace ? L"This will replace the five controls saved under this name."
                            : full ? L"Remove a saved layout from the tray menu or replace an existing one."
                            : !valid && !name.empty() ? L"Choose a name different from a built-in layout or Custom."
                            : L"Save the five controls together. Dictation settings apply to all layouts.";
        setText(GetDlgItem(dialog, IDC_NAMEHELP), help);
        setText(GetDlgItem(dialog, IDOK), replace ? L"Replace" : L"Save");
        EnableWindow(GetDlgItem(dialog, IDOK), valid);
        return valid;
    }
};

INT_PTR CALLBACK procedure(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam) {
    auto *prompt = reinterpret_cast<Prompt *>(GetWindowLongPtrW(dialog, DWLP_USER));
    try {
        if (message == WM_INITDIALOG) {
            prompt = reinterpret_cast<Prompt *>(lParam);
            SetWindowLongPtrW(dialog, DWLP_USER, lParam);
            SetWindowTextW(dialog, prompt->config ? L"Save layout" : L"Chat nickname");
            SetDlgItemTextW(dialog, IDC_NAMEPROMPT, prompt->config ? L"Layout name" : L"Chat nickname");
            SendDlgItemMessageW(dialog, IDC_NAMEINPUT, EM_SETLIMITTEXT, kNameLength, 0);
            const auto initial = prompt->name;  // EN_CHANGE runs synchronously
            SetDlgItemTextW(dialog, IDC_NAMEINPUT, initial.c_str());
            prompt->update(dialog);
            followTheme(dialog);
            return TRUE;
        }
        if (message == WM_COMMAND && prompt) {
            if (LOWORD(wParam) == IDC_NAMEINPUT && HIWORD(wParam) == EN_CHANGE) prompt->update(dialog);
            if (LOWORD(wParam) == IDOK && prompt->update(dialog)) return EndDialog(dialog, IDOK);
            if (LOWORD(wParam) == IDCANCEL) return EndDialog(dialog, IDCANCEL);
        }
        return themeDialogMessage(dialog, message, wParam, lParam);
    } catch (const std::exception &) {
        return EndDialog(dialog, IDCANCEL);
    }
}

}  // namespace

std::optional<std::wstring> askName(HINSTANCE instance, HWND owner, const std::wstring &initial, const Config *layouts) {
    Prompt prompt{initial, layouts};
    if (DialogBoxParamW(instance, MAKEINTRESOURCEW(IDD_NAME), owner, procedure,
                        reinterpret_cast<LPARAM>(&prompt)) == IDOK) return prompt.name;
    return std::nullopt;
}

}  // namespace tl
