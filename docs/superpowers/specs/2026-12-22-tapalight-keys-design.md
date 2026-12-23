# Tapalight 0.3: actions for the keys and dial

Adds to `2026-12-22-tapalight-native-design.md`. It replaces two lines there: "knob actions, shortcuts" is no
longer a non-goal, and "changing key assignments" is allowed in the one temporary form described here. "Saving
anything to the keypad" stays an anti-goal. Lines marked **(call)** were decided by the author, not the owner.

## Intent
The keypad already shows when an AI task needs its user. Its three keys and dial should also let them act on
that: go to the session, dictate to it, stop it. Each control does one configurable thing.

## Goals
- A "Keys and dial" page in the settings window.
- One action for each of six controls: left, middle and right key, dial press, dial left, dial right.
- The most likely actions suggested, and alternatives to choose from.
- Dictation goes into the AI app's own dictation, not Windows'.
- One source file for each kind of action.

## Non-goals
Hold and double-press actions, layouts for each app in front, the keypad's own layers and scripts, other keypads.

## Anti-goals
- Saving to the keypad, or changing any assignment before the user chooses an action.
- An action that approves something the user has not read. There is no "approve" action, and dictation never
  presses Enter. (Replaced on 2026-12-23 at the owner's wish: 0.6.0 has an "Accept" that sends Enter to an AI app
  or a terminal only. See `2026-12-23-tapalight-keypad-page-design.md`. Dictation still never presses Enter.)
- A modifier or key left held down. Logging what is typed, dictated or opened.

## What the keypad does (read on 2026-12-22, model 0x58, firmware 0x0903)
Command `0x10`, index 0 to 5; index 6 answers status `0x10`. A record is 56 bytes: 16 of header, then five
layers of 8. In a layer byte 0 is the mode and bytes 4 to 7 are its values.

| Index | Control | Own assignment, first layer |
|---|---|---|
| 0 | Right key | media 15, next track |
| 1 | Middle key | media 12, play/pause |
| 2 | Left key | media 14, previous track |
| 3 | Dial press | media 8, mute |
| 4 | Dial left | media 11, volume down |
| 5 | Dial right | media 10, volume up |

Mode 1 is a keyboard key: value 0 holds the modifiers and value 1 the USB key code; F19 to F24 are `0x6E` to
`0x73`. The layout and the control names come from github.com/paulboony/fiio-kb1k-config (MIT), and the records
read from the owner's keypad agree with it.

## Approaches
1. **Temporary assignment (chosen by the owner, as it needs no setting up).** While Tapalight runs, a
   control that has an action sends a key nothing else uses (F19 to F24). Tapalight takes that key and does the action. Nothing is saved, so quitting or
   replugging brings the user's own assignment back.
   F13 to F18 are left alone, because many keyboards can have F13 (the owner's rule).
2. **The user assigns F19 to F24 once in the SayoDevice configurator (the owner's fallback).** The keys then do
   nothing while Tapalight is closed. Both work with the same program: a control that already sends its own
   neutral key is used as it is, and nothing is written to it.
3. Leave the keys alone and intercept the media keys they send. Rejected: Windows does not reliably say which
   keyboard a blocked key came from, so other keyboards' media keys would change too.

## Hardware test that decides between 1 and 2
On the left key only. The owner asked for building to go ahead on assumptions while they were away, and to
check later:
- an unsaved write takes effect and reads back (**seen on 2026-12-22** with F13: accepted and read back; F19 to
  F24 use the same record);
- press and release arrive separately, so that hold-to-talk works (assumed);
- a replug brings the user's own assignment back (assumed; quitting writes it back in any case).

If the second is wrong, dictation becomes press to start, press to stop.

## Actions

| Control | Suggested | Alternatives |
|---|---|---|
| Left key | Go to the AI session that needs you | any key action |
| Middle key | Dictate (hold to talk) | any key action |
| Right key | Stop (sends Esc, only while an AI app or a terminal is in front **(call)**) | any key action |
| Dial press | Mute | any key action |
| Dial left, right | Volume down, up | scroll, zoom, switch tabs, undo/redo, previous/next track, step through AI sessions, two shortcuts of the user's own |

Key actions:
- **AI:** go to the session that needs you, dictate, stop, open Claude or Codex, new session, pause the lights,
  clear a finished light.
- **Keyboard:** any recorded shortcut; copy, paste, undo, screenshot and Enter ready made. Enter carries the
  warning that it can approve something unread.
- **Open:** an app, file, folder or web page.
- **Media:** play/pause, next, previous, mute.
- **Windows:** lock the PC, show the desktop, Windows' own dictation (Win+H).
- **Nothing**, and **keep the key's own function**, which is the default for every control.

A control whose action the keypad can do by itself (media keys, or its own function) is not reassigned, so it
works with no help from Tapalight **(call)**. With the suggested layout and the owner's assignments that leaves
the whole dial alone.

### Dictation
Hold, speak, let go. The text is left in the message box for the user to read and send.

| In front | What is sent |
|---|---|
| Claude desktop | Right Ctrl held for as long as the key is. "Dictate anywhere" must be on in Claude's settings. |
| Codex app (its program is `ChatGPT.exe`) | Ctrl+Shift+D on press, and again on release. |
| A terminal running Claude Code | The dictation key, Space by default, held. `/voice` must be on. |
| Anything else | Tapalight first goes to the AI app the user chose: the one that needs them, the last used, Claude or Codex. |

- The three shortcuts can be changed in Tapalight, as the user may have changed them in the apps.
- Codex's shortcut was read from the installed app, version 26.1215.9514, and is not documented.
- If the app in front changes while the key is held, the release goes to where the press went **(call)**. Codex
  gets its second tap when it is next in front, within a minute and if it is the same run of Codex.
- A release that Windows does not take (lock screen, consent prompt, a program running as administrator) is tried
  again until it does.
- Any other action lets go of the held key first.
- A held key is let go when the keypad vanishes, on sleep, on quit and after 5 minutes at most **(call)**.
- The window warns against giving Codex's system-wide dictation the same key as Claude's.

### Going to a session
Codex: `codex://threads/<id>`, for which the hook sends a Codex session's id whole. Claude desktop: `claude://code/needs-input`, which is undocumented and has not been
tried. If a link fails, or the session is in a terminal, the app is brought to the front instead. A session id
goes into a link only if it is made of letters, digits, `-` and `_` **(call)**, since it arrives by UDP.

## Safety of the temporary assignment
Same rules as for the lights:
- The packet builder takes the control, the new record and that control's own record. It throws unless the new
  one is the original itself, or the original with only the first layer changed to mode 1, no modifiers and that
  control's own key out of F19 to F24. Save still has no builder.
- The user's own records are on disk, flushed, before the first write. Every write is read back.
- A record that is neither the user's own nor ours was set by someone else and is never overwritten. If its first
  layer still sends our key, the restore counts as failed and the user's own record stays on disk.
- A control found holding its neutral key with no record of an original counts as assigned by the user, and is
  left as it is. If a record was lost instead, a replug brings the original back.
- Restored on quit, sign-out, sleep and when an action is removed; applied again on wake and after a replug.
- The keys are taken with `RegisterHotKey`, never with a keyboard hook, so Tapalight sees no other typing. They
  are taken from every keyboard while in use, and the window says so.
- FiiO's or SayoDevice's configurator could save the temporary keys for good if used while Tapalight runs. The
  window says to quit Tapalight first.
- Pausing the lights does not pause the keys **(call)**.

## Settings page
The window gains two tabs: "Status lights", which is what it shows today, and "Keys and dial".

```
+- Tapalight ----------------------------------------------+
| Keypad: connected                        Status: Working  |
| [Status lights] [Keys and dial]                           |
|                                                           |
|  Left key     [Go to the session that needs you  v] [...] |
|  Middle key   [Dictate                           v] [...] |
|  Right key    [Stop                              v] [...] |
|  Dial press   [Keep its own function             v] [...] |
|  Dial turn    [Keep its own function             v] [...] |
|                                                           |
|  Press a key on the keypad to find it in this list.       |
|  Changes are temporary: quitting brings your own back.    |
|                                                           |
|  [Use suggested layout]          [Bring back my own keys] |
|                                                 [Close]   |
+-----------------------------------------------------------+
```

- `...` opens the action's details: the shortcut to record, the file or address to open, the dictation keys.
- A control being pressed is highlighted. Its action is not done while this page is in front **(call)**.
- Changes apply and are stored at once, as on the first page.
- Works from the keyboard and scales with the display.

## Structure
`src/actions/` has one file for each kind of action and one list, as `src/tools/` does for AI tools. An action
gives its id, name, settings, and what to do on press and release. It asks for keys to be sent and things to be
opened through an interface, so that tests record what would happen and nothing real is typed or opened.

## Checking
- Tests against a pretend keypad: refusal of every write outside the rule above, restore after a crash, replug,
  sleep, a damaged file, and held keys let go in each case.
- `--simulate` copies never take keys from the real keyboard, send real ones or open anything.
- Then on the owner's keypad, with their agreement: each suggested action, dictation in each app, unplugging
  while a key is held, sleep and quit.

## Not verified
That an unsaved assignment works and reverts on this keypad. That the apps accept keys sent by another program.
That the message box has the focus after going to a session. `claude://code/needs-input`.

## Addition, 0.3.1: a window for many AI tools, and About
The owner asked on 2026-12-22 for the settings window to follow the modularity of the AI tools ("potentially 20
could be used at the same time, although more likely just a few"), and for an About button with links to the
GitHub repository and to ko-fi.com/an1uk, the latter also as a button in the README. The rest is the author's
**(call)**.

- **Everything about one AI tool is in its file in `src/tools`**, now also: the program names of its desktop app,
  how to start it, its links (a session, one that is waiting, a new one), its dictation shortcut and whether
  that is held or tapped, and its dictation key in a terminal. Nothing in `src/actions`, `src/app` or `src/core`
  names a tool. A tool may leave out any of it, and the window then does not offer it.
- **The list of tools** has a fixed height and scrolls: tool, state, and a Connect or Disconnect button for each.
  Connected tools come first, then by name; the order is set when the window opens, so that nothing moves under
  the pointer. With few tools the list is only as high as they need. What a tool cannot report is told in its row.
- **Actions** do not grow with the tools: "Open an AI app" and "New AI session" ask which one. The ids of 0.3.0
  (`ai-claude`, `ai-codex`, `ai-new-claude`, `ai-new-codex`) are read as these.
- **The dictation dialog** has one list of apps and the shortcut of the one chosen. The settings of 0.3.0 are kept.
- **Problems** are listed by tool in the box that already scrolls.
- **About** shows the name, version, what it is in a line, the licence, and the two links. They open in the
  browser. The version is written in one file that the app and the installer both take.
- A test build with 20 tools, made by exchanging the list of tools, checks all of this. It is never shipped.

## Addition, 0.3.2: the keypad itself sends Claude's dictation key
Found on 2026-12-23 with the owner at the keypad. "Dictate anywhere" (Claude 19.39161.7: Settings, Desktop app, Quick
write) ignores every key press that a program makes, so the Right Ctrl of 0.3.1 did nothing. With the middle key
assigned Right Ctrl on the keypad, unsaved, Claude listened while it was held and the words appeared. The
owner asked for this: "make the app make the fiio to send the right ctrl keypress instead when configured".

- **A tool's file says that its app hears only a real key.** Claude's does. Nothing else names a tool.
- **While such an app is in front**, a control that dictates is lent that app's shortcut itself: modifiers and at
  most one key, in the keypad's own form. Tapalight then sends nothing for it and hears nothing of it. At all other
  times the control has its neutral key, so that Codex and a terminal are dictated to as before.
- **Which app is in front** comes from a Windows event (SetWinEventHook, out of context), not from asking often.
- **Whether the key is held cannot always be known.** Seen on 2026-12-23, twice: 0.4 s into a hold a program, most
  likely Claude, sends Windows a key-up for Right Ctrl, and the keypad's own release then never shows, neither in
  GetAsyncKeyState nor in raw input. So Right Ctrl reads as up while the user still holds it and speaks.
- **A change while the key is held did no harm.** Seen once: the middle key was given F20 two seconds into a hold.
  Claude listened on for about 4.5 s and gave the words, no F20 came, and no Ctrl stayed down. So the keypad most
  likely releases what it pressed. Tapalight therefore waits with a change only while Windows shows the lent or the
  neutral key as down, for at most 2 s, and then makes it. It never takes "up" as proof that the key was let go, and
  starts nothing, and ends nothing, because of it.
- **A lent key left down.** If Windows still shows a lent key as down after the keypad has gone, or after a change
  and those 2 s, Tapalight lets go of it once. It never presses one. Where Windows does not take that, or does not say
  what is down (lock screen, consent prompt, a program running as administrator), it is tried again until it does, and
  for half a second on quit. A keypad that fails but is still there keeps its key: it can be let go of there.
- **Any other action of Tapalight's lets go of the held key first**, also one that the keypad holds, if Windows shows
  it as down. Otherwise Stop would be Ctrl+Esc. A key of the same name held on another keyboard cannot be told from it.
- **The app used last** is also one in front of which the keypad had the key that dictates. Whether it was pressed
  there is not known. A terminal does not count, as most of what is typed there has nothing to do with it.
- **Never saved.** Changing apps writes to the keypad's temporary memory only. The owner's own assignments are on
  file before the first write, and so is each record lent, so that after a crash it is known as ours. Changing apps
  writes nothing to disk.
- **Going to Claude first** takes a press of its own: the key pressed elsewhere brings Claude forward, the next one,
  held, dictates. Tapalight sends no software key that such an app would ignore.
- A shortcut that the keypad cannot send is refused in the dialog, with the reason.
- The dialog and the README give the whole path to the setting, and say that the key has to be held while speaking.

### The same for every action that is a plain key
The owner then asked: "make all configurations so they send the actual key necessary". So a control whose action is
nothing but a key is lent that key itself, and Tapalight sends nothing for it.

| Action | Sent by |
|---|---|
| Play, next, previous, mute, volume, tracks | the keypad, as a media key |
| Copy, paste, undo, screenshot, Enter, tabs, undo and redo, show the desktop, Windows' dictation, the user's own shortcuts | the keypad, as a shortcut |
| Dictation where a key is held (Claude, a terminal) | the keypad, while that app is in front |
| Dictation where one tap starts it and another ends it (Codex) | Tapalight, because the release has to send the second tap |
| Stop | Tapalight: only an AI app or a terminal may get Esc, and exactly one, as a held key repeats and two mean something else in Claude Code |
| Scroll, zoom | Tapalight: they are the mouse wheel |
| Going to a session or an app, opening, locking, the lights | Tapalight: they are no keys |

- These assignments, dictation apart, do not depend on the app in front, so changing apps writes nothing for them.
- **A shortcut that the keypad cannot send** (more than one key besides the modifiers, or a key without a USB code) is
  sent by Tapalight as before. Only an app that hears nothing but real keys has it refused in the dialog.
- **Letters go by the user's keyboard layout.** The keypad sends a position on the keyboard, not a letter, so the
  position is looked up in the layout in use, and again when the layout changes.
- A held key now repeats as on any keyboard. The README says so.
- **While the page "Keys and dial" is in front**, every control with an action has its neutral key, so that it is
  highlighted and its action is not done. One that does its action by its own assignment is left alone, and not shown.
- **An older version does not know a lent shortcut or media key.** 0.3.1, started after a crash of this one, takes it for
  someone else's and leaves it there; only a replug brings the user's own back. A released version cannot be taught it,
  so this limit is accepted, and the README gives the way round it.
- The keypad's own assignment stays where it already sends the wanted key. Only the exact record that the chosen
  action needs may be written; the media codes are those seen in the owner's own assignments: 8, 10, 11, 12, 14, 15.
