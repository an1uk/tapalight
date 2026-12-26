// Numbers shared by app.rc and the code.
#pragma once

#define IDI_APP 1
#define IDD_SETTINGS 100
// What an action still has to be told.
#define IDD_SHORTCUT 400
#define IDD_TWOSHORTCUTS 401
#define IDD_TARGET 402
#define IDD_DICTATION 403
#define IDD_TOOL 404
#define IDD_ABOUT 405
#define IDD_MESSAGE 406
#define IDD_NAME 407
#define IDC_NAMEINPUT 333
#define IDC_NAMEHELP 334
#define IDC_NAMEPROMPT 335

#define IDC_KEYPAD 101
#define IDC_STATUS 102
#define IDC_SWEEPNOTE 103
#define IDC_TOOLSNOTE 104
#define IDC_CLEARLABEL 105
#define IDC_MINUTES 106
#define IDC_MINUTESLABEL 107
#define IDC_DEFAULTS 108
#define IDC_PROBLEM 109
#define IDC_STARTUP 110
#define IDC_TABS 111
#define IDC_TOOLLIST 112
#define IDC_ABOUT 113
#define IDC_ALERTLABEL 114
#define IDC_ALERT 115
#define IDC_ALERTSOUND 116

// One for each of the four looks, in the order of the rows.
#define IDC_NAME 120
#define IDC_COLOUR 130
#define IDC_STYLE 140
#define IDC_TRY 150
// Not controls but what the menu of a colour sends: the colour dialog for a status, and a colour of the list for it
// (IDC_PRESET + 16 * the status + the colour).
#define IDC_PICKCOLOUR 500
#define IDC_PRESET 510

// The page "Keys and dial": from IDC_KEYS up to IDC_KEYS_END.
#define IDC_KEYS 160
#define IDC_LAYOUTLABEL 160
#define IDC_LAYOUT 161
#define IDC_PICTURE 162
#define IDC_KEYHINT 163
#define IDC_KEYTITLE 164
// What the control that is being set can do, in two columns: KEY_CHOICES places, of which those not needed are
// hidden. The last one in use is "Something else", under both, with the list of all the rest and the button for its
// details beside it, and under it what there is to warn of. The page puts each where it belongs.
#define IDC_KEYCHOICE 165
#define KEY_CHOICES 7
#define IDC_KEYOTHER 172
#define IDC_KEYMORE 173
#define IDC_KEYWARNING 174
#define IDC_KEYNOTE 175
// In place of the choices while the window offers a layout.
#define IDC_OFFER 176
#define IDC_USELAYOUT 177
#define IDC_CHOOSEOWN 178
#define IDC_SAVELAYOUT 179
// The keycaps, made at run time in the picture: KeypadPicture::kControls of them.
#define KEYPAD_CLASS "Tapalight.Keypad"
#define IDC_KEYCAP 180
#define IDC_KEYS_END 185
// Where the choices are, in dialog units: the first, and from one to the next.
#define KEY_CHOICE_TOP 136
#define KEY_CHOICE_STEP 10
#define KEY_CHOICE_LEFT 11
#define KEY_CHOICE_WIDTH 121
#define KEY_CHOICE_ACROSS 123
#define KEY_ELSE_WIDTH 60
#define KEY_OTHER_LEFT 72
#define KEY_MORE_LEFT 215
#define KEY_WARNING_LEFT 7

// Made at run time in the list of tools, IDC_TOOL_SPAN for each.
#define TOOL_LIST_CLASS "Tapalight.Tools"
#define IDC_TOOL 200
#define IDC_TOOL_SPAN 4

// In the dialogs for an action's details. IDC_SHORTCUT is the first of two.
#define IDC_SHORTCUT 300
#define IDC_SHORTCUTNAME 305
#define IDC_TYPE 310
#define IDC_TARGET 311
#define IDC_PICKFILE 312
#define IDC_PICKFOLDER 313
#define IDC_WHERE 314
#define IDC_DETAILPROBLEM 315
#define IDC_DICTATIONNOTE 316
#define IDC_TOOLCHOICE 317

// In the About box.
#define IDC_ABOUTICON 320
#define IDC_SOURCE 321
#define IDC_SUPPORT 322
#define IDC_ABOUTNAME 323

// In a message over one of the windows.
#define IDC_MESSAGEICON 330
#define IDC_MESSAGETEXT 331
#define IDC_MESSAGEOTHER 332
