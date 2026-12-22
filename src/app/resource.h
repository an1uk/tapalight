// Numbers shared by app.rc and the code.
#pragma once

#define IDI_APP 1
#define IDD_SETTINGS 100

#define IDC_KEYPAD 101
#define IDC_STATUS 102
#define IDC_TOOLS 103
#define IDC_LIGHTS 104  // this and everything below it moves down to make room for the tool rows
#define IDC_CLEARLABEL 105
#define IDC_MINUTES 106
#define IDC_MINUTESLABEL 107
#define IDC_DEFAULTS 108
#define IDC_PROBLEM 109
#define IDC_STARTUP 110

// One for each of the four looks, in the order of the rows.
#define IDC_NAME 120
#define IDC_COLOUR 130
#define IDC_PULSE 140
#define IDC_TRY 150

// Made at run time, IDC_TOOL_SPAN for each tool.
#define IDC_TOOL 200
#define IDC_TOOL_SPAN 4
