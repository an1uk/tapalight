// Asks for what an action has to be told: a shortcut or two, what to open, or how to dictate.
#pragma once
#include <windows.h>

#include "actions/action.h"

namespace tl {

// The dialog starts from what binding and dictation hold. True, with the new values in them, if the user pressed
// OK; they are usable then. False if nothing is to change, or the owner was closed meanwhile. The action must have a
// Detail.
bool askDetails(HINSTANCE instance, HWND owner, const wchar_t *control, const Action &action, Binding &binding,
                Dictation &dictation);

}  // namespace tl
