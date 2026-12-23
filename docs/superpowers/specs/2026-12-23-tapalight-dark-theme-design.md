# Dark theme: design

The owner asked: "add a dark theme and make automatically switch with windows theme selection."

## What it does
- Every window of Tapalight is dark while Windows is set to dark for apps (Settings, Personalisation, Colours, "Choose
  your default app mode"), and light otherwise. An open window changes at once, with nothing lost that was typed or
  chosen. There is no setting of its own.
- Covered: the settings window with both pages, its list of tools and its tooltips; the details dialogs; About; the
  title bars; the tray menu; open lists, scroll bars and edit boxes; the colour dialog; the file and folder dialogs;
  and the messages shown over the settings window.
- Light mode looks as it does today.
- **High contrast wins.** While it is on, Tapalight uses the system's colours and none of its own.
- Colours that mean something stay: the colour buttons show the true colour of each light.

## How
- **One file, `src/app/theme.{h,cpp}`,** knows the colours and all that Windows needs to be told. A window calls it
  when it opens and passes it the messages about colour; no other file asks which theme is on.
- The mode is `AppsUseLightTheme` under `HKCU\Software\Microsoft\Windows\CurrentVersion\Themes\Personalize`, read
  only; absent means light. The change is told by WM_SETTINGCHANGE with "ImmersiveColorSet", and a change of high
  contrast by its own WM_SETTINGCHANGE and WM_THEMECHANGED. No timer.
- Title bars use the documented DwmSetWindowAttribute. For lists, scroll bars and menus Windows has no documented
  way; the usual one is the "DarkMode_" visual styles and two unnamed functions in uxtheme.dll. They are looked up when
  the program runs, only on Windows builds known to have all of it (19041 or later), and only from the system folder.
  **Where anything is missing, the whole window stays light**, never half dark or unreadable.
- What those styles do not cover (tabs, the text of check boxes, disabled text, links) Tapalight draws itself, keeping
  the focus mark, the disabled look and what a screen reader is told.
- Windows' own message box cannot be dark. The messages shown over the settings window use a small dialog instead,
  with the same words, icon sense, sound and keys. Those shown without a window, when starting or quitting fails, stay.

## Quality
- Text on its background has a contrast of at least 4.5 to 1, a disabled one 3 to 1, and the edge of a control and the
  focus mark 3 to 1. A unit test works these out from the colours.
- Still light: no new dependency, no disk write, own files under 2 MB, idle private memory within 0.3 MB of 0.3.2.
