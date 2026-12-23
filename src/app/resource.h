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

#define IDC_KEYPAD 101
#define IDC_STATUS 102
#define IDC_TOOLS 103
#define IDC_LIGHTS 104  // this and everything below it moves with the height of the list of tools
#define IDC_CLEARLABEL 105
#define IDC_MINUTES 106
#define IDC_MINUTESLABEL 107
#define IDC_DEFAULTS 108
#define IDC_PROBLEM 109
#define IDC_STARTUP 110
#define IDC_TABS 111
#define IDC_TOOLLIST 112
#define IDC_ABOUT 113

// One for each of the four looks, in the order of the rows.
#define IDC_NAME 120
#define IDC_COLOUR 130
#define IDC_PULSE 140
#define IDC_TRY 150

// The page "Keys and dial": from IDC_KEYS up to IDC_KEYS_END. The first three are one for each of its five rows.
#define IDC_KEYS 160
#define IDC_KEYNAME 160
#define IDC_KEYACTION 165
#define IDC_KEYMORE 170
#define IDC_KEYHINT 175
#define IDC_KEYWARNING 176
#define IDC_KEYNOTE 177
#define IDC_SUGGESTED 178
#define IDC_OWNKEYS 179
#define IDC_KEYS_END 180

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
