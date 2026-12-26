# Tapalight in detail

What the [README](../README.md) leaves out: how far each version has been tried, the settings one by one, how the
keys work, the known limits and what nobody has seen yet.

## Status: early (0.8)

The current source adds **Review chats**, **Review waiting chats**, a **Multi-agent** layout with one
light per chat key, a pause before Accept can act after switching, dictation lights and an interactive tray
menu. You can [save and switch layouts](#saved-layouts), give chats temporary names and hold the dial
in the [chat list](#choosing-a-session) to pin chats or quiet individual requests. The list distinguishes
questions from permissions and shows the operation when available. These changes have been tried under
Wine with the simulated keypad. They still need checking on Windows with a KB1 and the AI apps.

0.8 adds an action, **Choose an AI session**: a key opens a list of your chats, with the folder each works in, and the
dial chooses from it. Going to a chat of Claude's desktop app now goes to that very chat. If you turn it on, a Windows
message says when a chat has waited for you. The list and settings have been tested under Wine with a pretend
keypad. The link to a Claude chat was tried by hand, without Tapalight.

0.7.2 lets Stop act when its press reaches Tapalight while it is still opening something; such a press was ignored
before. When it starts and finds keys of the keypad still set for it from an earlier run, it says so once, in a short
Windows message. The two readers of Codex's `config.toml` have a fuzz target of their own. None of it has been tried on a real keypad: Stop was tried with the tests' pretend opening only, and the
message has not been seen.

0.7.1 keeps Accept from pressing Enter while you hold Ctrl, Shift, Alt or the Windows key, and when the press reached
Tapalight more than half a second late. The hook says nothing for input that bears Cursor's mark. Git Bash's window and
ConEmu count as terminals. None of it has been tried on a real keypad or with a real AI app.

0.7 says when Codex is still waiting for you to trust Tapalight's hooks, and where in Codex to do that. It has been
tried with a pretend keypad and made-up Codex files only.

0.6.2 says why when a key can do nothing, scrolls three times as far for each click of the dial, and lets Accept and
Stop work in VS Code and Cursor. 0.6.1 stops the light staying on "Needs you" after Codex has moved on.

0.6 makes the **Keys and dial** page start from a picture of the keypad, offers the layout that vibe coding keypads
have, and adds two actions: **Accept or send** and **Switch mode**. 0.5 added lights that sweep across the keypad,
and gave the AI tools a page of their own. 0.4 added dark windows. 0.3 added actions for the keys and dial; none is
on until you choose it. **0.5 and 0.4 have been tried with a pretend keypad only, and of 0.6 only the keys and the dial
briefly on a real one** (the sweeps were worked out
on a real keypad with a trial script, not with the app); **0.3.2 has been tried by hand on one real keypad only**:
holding a key dictated in Claude, a press elsewhere brought an AI app forward, changing apps while holding the key
left no Ctrl down, the dial kept its volume and mute, and quitting brought the owner's keys back. Lighting the keys
and restoring them was confirmed on the same keypad with 0.2, whose installer also passed a silent install, upgrade
and uninstall trial on one PC. See [What is unverified](#what-is-unverified) before relying on it.

When several tasks run at once, the light of the one that needs you wins. "Finished" clears after 2 minutes, or
with your next prompt.

## Requirements

- Windows 10 1809 or later, 64-bit.
- A FiiO KB1 on firmware `0903`. Other models and firmware are left untouched.
- Claude Code, Codex, or both.

Nothing else needs installing: there is no .NET or other runtime to add.

## Install

Download `TapalightSetup.exe` from
[Releases](https://github.com/an1uk/tapalight/releases), where the newest is a pre-release, or build it as the
README says. It is **not code-signed**, so Windows SmartScreen will warn you: choose *More info*, then *Run anyway*. No
administrator rights are needed.

Double-click the Tapalight dot by the clock and press **Connect** beside Claude Code or Codex. Restart any
open Claude sessions.

Codex runs Tapalight's hooks only once you have trusted them there. In the Codex app, select **Review hooks** where
you type, or open **Settings > Hooks**; in a terminal, type `/hooks` in Codex. Trust the hooks that run `tapalight-hook.exe`,
then start a new chat. Until then the row of Codex says "Waiting for you to trust it in Codex". Tapalight never
trusts them for you: Codex asks so that no program can add hooks unseen.

**Upgrading from 0.1.0:** run the new installer. It asks the running app to restore your lighting and quit,
removes the .NET files the old version left, and keeps your connections.

**Upgrading from 0.2.0:** run the new installer. Your lights, connections and settings stay as they are, and
every key keeps its own function until you choose an action for it.

**Upgrading from 0.3, 0.4 or 0.5:** run the new installer. The actions and dictation shortcuts you chose are kept.
A key you gave **Stop** still stops; it is now called **Stop or reject**.

**Codex after upgrading to 0.7:** nothing changes until you press **Disconnect** and **Connect** again. Do that only
if you want Codex to stop saying that it has cut down the time of two hooks (`SessionEnd` and `Interrupt`). By its
source it should not ask you to trust them again, unless another program's hooks stand after Tapalight's in
`hooks.json`: Tapalight's then move, and Codex knows them by their place.

**Going back to 0.1.0 is not supported.** If you must, uninstall Tapalight and replug the keypad first.

**Uninstalling** removes Tapalight's hooks, its Start with Windows entry and its own files. If your lighting or
keys could not be restored, the saved copies of them are left in `%LOCALAPPDATA%\Tapalight` so that a later
install can put them back.

## Tray menu

Right-click the Tapalight dot by the clock. Each chat counts once, even if it has several requests.

- **Review waiting chats** lists just the chats asking for input. **All sessions** also includes chats that
  are working, finished or failed. Choose a row with the mouse or arrow keys and Enter. You can use either
  menu without a dial. Both use the [same letters and destinations](#choosing-a-session) as the keypad list.
- **Chat nicknames** lets you name a session, for example **Login fix**. The name takes the folder's
  place in the tray and on the dial. Save a blank name to show the folder again. A nickname follows the
  chat through new turns and disappears when the session ends or Tapalight quits.
- **Request reminders** has one entry per question or permission request. **Bash permission #3 · 2 min**
  means request 3 arrived two minutes ago. The operation appears when the tool supplies a short name.
  The number distinguishes requests even when the same chat has several. **I've seen this** quiets
  that request until it ends. **Remind me in 5 minutes** and **Remind me in 15 minutes** bring its light
  back if it still needs you. **Restore reminder** brings it back immediately. None of these commands sends
  a key, answers a question or grants permission.
- A chat with only quiet requests uses the working colour. **All sessions** still lists it as **Waiting
  quietly**. A new request can light up the same key and trigger an alert. An answer, an ended session or a new
  turn retires the old request, even if its menu is still open.
- **Pin chat A** and **Pin chat B** appear when you use the corresponding [chat shortcuts](#multi-agent).
  Choose a session or return the key to **Use automatic assignment**. Pins and reminder choices stay in
  memory and disappear when you quit Tapalight.
- **Clear finished sessions** clears a single finished or failed turn. With several results, **Clear all shown
  results** clears the ones in that menu. A new result in the same chat stays visible, even if it came in while
  the menu was open. Visiting a chat leaves its result alone.
- **Switch layout** applies any built-in or [saved layout](#saved-layouts) and briefly displays its name.
- **Pause for 15 minutes** puts your own lighting back and silences waiting alerts. **Pause until resumed**
  does the same without a timer. **Resume** shows the time left, if any, and brings back the current status
  immediately. You can still use the keys and review chats while paused.

The menu shows the chats as they were when you opened it. Reopen it to refresh the list. If a chat leaves or
its destination changes, Tapalight asks you to check the list again. Opening a chat from here gives the same
one-second protection against an accidental **Accept** as choosing with the dial.

## Settings window

Double-click the tray icon, or right-click it and choose **Settings**. The window has three pages,
**Status lights**, **Keys and dial** and **AI tools**.

- **Keypad and status:** whether the keypad is found, and what is being shown.
- **Status lights:** a colour and a style for each status. A colour opens a short list (red, orange, yellow, green,
  cyan, blue, purple, pink, white), with **Other colour…** for any other. **Try** shows that look for 3 seconds, a sweep for 8.
  **Clear "Finished" after** takes 1 to 60 minutes and applies to "Failed" too. **Defaults** puts them back.
  **Tell me when a session needs me** is a Windows message, off until you choose it: see [The alert](#the-alert).
  The styles are:
  - **Solid** and **Pulse**, on all four lights at once except for the [review dial](#choosing-a-session),
    [Multi-agent layout](#multi-agent) and [dictation light](#dictation).
  - **Sweep:** each light pulses in turn, from the left key to the dial, and then again. Tapalight starts the four
    lights a moment apart and the keypad keeps them going by itself, so nothing more is sent to it.
  - **Sweep there and back:** the pulse goes to the dial and returns. The keypad cannot do this by itself, so
    Tapalight sends it two or three commands a second for as long as it shows. Like every other look, none of
    them is saved to the keypad.
- **AI tools:** every tool Tapalight works with, now Claude Code and Codex, whether or not you have it. Tapalight
  does not look for what is installed. Connect or disconnect each one, and see when it was last heard from. What a tool cannot report is
  said under it: Codex cannot report "Failed". The tools connected when the window opens come first, then the
  others by name. The list scrolls if there are more than fit. Tab, the arrow keys, Page Up, Page Down, Home and
  End go through it.
- **Start with Windows.**
- **About:** the version, and links to this page and to Ko-fi, which open in your browser.

The windows are light or dark as Windows is set for apps, and change with it. High contrast is left as it is.

Changes apply and are stored at once. Nothing is ever saved to the keypad.

## Keys and dial

The **Keys and dial** page shows the keypad: its three keys and the dial, whose ring is the turn and whose middle is
the press. Each says what it does now. Click one, or press it on the keypad, and choose from the few things such a
control is mostly used for:

| | The choices |
|---|---|
| A key, or the dial's press | Accept or send, Stop or reject, Dictate, Go to the session that needs you, Switch mode |
| Turning the dial | Scroll, Step through the AI sessions, Volume |

After them come **Keep its own function**, which every control does at first, and **Something else**, with all the
other actions in one list. **Set up...** opens the details of an action that has any.

**Layout** sets all five at once:

| Layout | Left | Middle | Right | Dial press | Dial turn |
|---|---|---|---|---|---|
| Vibe coding (recommended) | Accept or send | Dictate | Stop or reject | Go to the session | Scroll |
| Review chats | Accept or send | Dictate | Stop or reject | Review chats | Scroll |
| Sessions and volume | Go to the session | Dictate | Stop or reject | Mute | Volume |
| Multi-agent | Go to chat A | Go to chat B | Stop or reject | Choose an AI session | Scroll |
| My keypad's own keys | its own | its own | its own | its own | its own |

When every control is still its own and there are no saved layouts, the page opens with the first layout as an offer, and
**Use this layout** turns it on. Nothing changes before that click. "Sessions and volume" is what **Use suggested
layout** set up to 0.5.

- **Accept or send** presses Enter once for each press, and only while an AI app, a terminal, VS Code or Cursor is in
  front. It approves what is asked there, so read it first. Holding the key does not repeat it. While you hold Ctrl,
  Shift, Alt or the Windows key it presses nothing and says so: with one of them Enter is another key. It also
  presses nothing, and says so, if the press reached Tapalight more than half a second late, as it can while Tapalight
  opens something or the PC is very busy. Tapalight also discards presses made while choosing a chat or layout and for
  one second after closing the list, finding no chat to list, or asking Windows to open an AI app or chat.
  The second starts when Windows returns, even if opening the chat took a long time. Check where the focus is
  before pressing again. This guard applies to **Accept or send**. A plain Enter or a shortcut can still act.
- **Stop or reject** presses Esc, in the same places only.
- **Switch mode** presses the key that changes mode. Only Claude Code in a terminal has one so far, Shift+Tab, so
  that is what a terminal in front gets, whatever runs in it. In an AI app's own window, and anywhere else, the key
  does nothing.

The other actions:

- The other **AI** actions let you review chats, choose a session from a list, open an AI app, start a new
  session, pause the lights or clear a finished light. For opening an app or starting a new session, choose
  Claude or Codex. The app is shown with the action, and **Set up...** changes it.
- **Keyboard:** a shortcut of your own, copy, paste, undo, screenshot, Enter. Enter can approve something you
  have not read, wherever you are.
- **Open:** an app, file, folder or web page.
- **Media:** play or pause, next, previous, mute.
- **Windows:** lock the PC, show the desktop, Windows' own dictation.
- **For turning the dial:** zoom, switch tabs, undo and redo, previous and next track, two shortcuts of your own.
- **Nothing.**

When a key can do nothing, a short Windows message says why: that no AI chat is waiting, say, or that Accept does not
work in the program in front. The same message comes at most once in 10 seconds. Windows does not show it while Do not
disturb is on; to have none at all, turn off Tapalight's notifications in Windows' settings.

While this page is in front, a key that has an action is lit in the picture and its action is not done, so you can
find out which is which. One whose own function already is its action, such as a dial that does the volume, works as
always and is not shown.

### Saved layouts

On **Keys and dial**, set up the five controls and choose **Save as…**. Enter a name and press **Save**.
To update an existing layout, use its name and press **Replace**. You can keep up to 32 named layouts.
The five assignments and their details are saved together. Dictation settings, lights and alerts apply
to every layout. Save any changes you want to keep before switching.

Select a layout in Settings or use **Switch layout** in the tray menu. For keypad control, set a key
or the dial press to **Something else → Keypad: Switch layout** and give the dial turn an action such
as Scroll. Close Settings, press the assigned key, turn to choose and press the dial or the same key to
apply. The name appears briefly, even with no AI chats open. The list closes after eight seconds of
inactivity. To switch back with the keypad, include **Switch layout** in both saved layouts. From a
built-in layout, use the tray menu to return.

To delete a layout, choose **Switch layout → Remove saved layout** from the tray menu and confirm.
The current controls keep working. You can save them again under another name.

### Multi-agent

On **Keys and dial**, choose **Layout → Multi-agent** to follow two chats side by side. The left key
shows chat A and the middle key shows chat B. Each key uses that chat's status colour. Press it to visit
the chat. If the tool has no link to that chat, check the waiting list, app or terminal that comes forward.
The red **Stop** key sends Escape when an AI app, terminal, VS Code or Cursor is in front. The two chat
keys take the places of Accept and Dictate.

Tapalight fills the keys automatically. A chat keeps its key when another chat starts waiting or moves
up the list. To choose a particular chat, right-click the tray icon and select **Pin chat A (left key)**
or **Pin chat B (middle key)**. Moving a chat from one key to the other swaps the assignments. A key
becomes available again when its chat disappears, including when a finished result clears. Removing a
shortcut also releases its pin.

The dial shows the highest-priority status of all other chats, in order of waiting, failed, finished,
then working. Press it to list **all** sessions, including the two on keys. Turn to scroll or, while the
list is open, to choose. Unused chat lights and a dial with no other chats stay dark. Sweeps become pulses
on individual lights. Pause, idle and quit restore the keypad's own lights.

You can also choose **Go to chat A** or **Go to chat B** separately under **Something else**. The
independent lights apply when all five controls match the Multi-agent layout.

### Choosing a session

Choose the **Review chats** layout for the usual three keys and scrolling, with a press of the dial to review
chats. To keep your other controls, select just the dial press or a key, then **Something else**. There are
three ways to use the list.

- **Review chats (open one or choose)** goes straight to the only visible chat if it has its own link. With
  several chats, even if just one needs you, or without a direct link, it opens the list. If the link fails,
  you get the list and a warning. With no chats it tells you so.
- **Review waiting chats** goes straight to the only waiting chat if it has its own link, however many other
  chats are working. Several waits, a missing direct link or a failed link give you a list of the waits
  alone. The list stays filtered as chats change. If the highlighted chat stops waiting, the list closes
  and a second press made just then is ignored. If nobody is waiting when you press, you get the full list,
  even for one chat.
- **Choose an AI session** always opens the list when there are chats, even for one chat with a direct link.

With either review action on the dial, its light is steady for a direct link and pulses for a choice. It keeps the
status colour. Sweeps and previews take precedence over the dial. When there are no chats or the lights are
paused, the dial has its own lighting.

The newest visible request is selected first. A waiting chat shows how long it has waited. A row can say
**1 question, 2 permission requests** if those events are still visible. Only an explicit question event
counts as a question. Tapalight never reads the question or command. A command you already approved can
count until it finishes. Two chats from the same tool in the same folder have letters like **[A] api** and
**[B] api**. Their letters stay with them when the order changes. They are local to Tapalight, kept in memory
and can be reused when a chat leaves.

**Chat link** means Tapalight can request that chat by ID. **Waiting list** opens the app's list of waiting
chats. **Check tab** means only the app or a terminal can be brought forward. **Link failed** means the direct
attempt failed. Choosing that row retries the link and can bring forward the app or a terminal instead.

- Turn the dial to choose. Then press the same key again, or the dial, to go to that chat. Two quick presses therefore go
  to the chat that asked last.
- With the list already open, **hold the dial for just over half a second** to see actions for the highlighted
  chat. Let go, turn to an action and press to confirm. You can open the chat, pin or unpin a chat key,
  clear a finished result, mark one request seen, snooze it for 5 or 15 minutes, or restore its reminder.
  **Back to chats** keeps your place. The actions close after eight seconds of inactivity. If a request ends
  while you choose, the next request stays untouched.
- **Stop** closes the list and acts immediately, even on the dial. A separate **Accept** leaves the list and
  your choice alone. When the dial press is Accept, it chooses the highlighted chat without sending Enter.
  Other keys handled by Tapalight close the list and do their action.
- After 4 seconds without a turn the list goes by itself, and nothing is opened. The dial does nothing for a second after
  that, or after its last turn in that time, and Tapalight says so, as you probably meant the list. If its press is Stop
  it still acts. **Choose an AI session** and **Review chats** still work.
- Once a press of the dial has chosen a chat, another press of it does nothing until about a second after Tapalight has
  asked Windows to open that chat, so that pressing twice approves nothing there. An app that is slow to appear may take
  longer than that. A press does nothing for a second after there was no chat to show, either. Turning the dial does its
  own action then, and a press set to Stop, **Choose an AI session** or **Review chats** still acts.
- The list leaves the keyboard with the program in front. Tapalight gives Windows accessibility the
  highlighted row and its position in the list. This can include a folder, nickname, operation or layout name.
- The dial's turn needs an action of any kind, as Tapalight otherwise leaves it alone. While the list is open it moves
  the choice; afterwards it does its own action again.

### The alert

**Tell me when a session needs me**, on **Status lights**, shows a short Windows message such as "Claude Code needs you."
once a request has waited for 5 seconds, once for each request. It never names the folder, as Windows keeps such messages.

- **When its app is not in front** leaves out a chat whose app was in front at any time since it asked. For a chat that is
  not known to be in Claude's desktop app, a terminal, VS Code or Cursor in front counts too, as nothing says where it is.
- **Always** tells you whatever is in front.
- **With a sound** adds Windows' own sound for messages.

When a snooze ends or you restore a reminder, its light returns immediately. The same five-second wait
and foreground rules apply again to that request. There is no alert while the lights are paused, and
Windows shows and sounds none during Do not disturb.

## How the keys work
While Tapalight runs, it lends the keypad other keys. **Nothing is saved to the keypad.** Your own keys are put back
when you quit, sign out or put the PC to sleep, and unplugging the keypad should too (seen for the left key).
If Tapalight ends without doing that, as when it crashes or is ended from outside, the keypad may be left with the lent
keys until it is unplugged or Tapalight runs again, and a key that sends F19 to F24 does nothing by itself meanwhile.
When Tapalight next starts and finds such a key, it asks Windows to say so once, as soon as the keys are right again.

| Sent by | Actions |
|---|---|
| The keypad, as a real key | Media, volume and tracks; copy, paste, undo, redo, screenshot, Enter, tabs; show the desktop, Windows' own dictation; your own shortcuts; dictation while Claude or a terminal is in front |
| Tapalight | Accept, Stop, Switch mode, scroll, zoom, dictation in Codex, going to a session or an app, opening, locking, the lights |

- **A key that the keypad sends repeats while you hold it**, as on any keyboard. Hold *Paste* and it pastes again and
  again.
- For what Tapalight does, the control sends a key that hardly any keyboard has, F19 to F24, and Tapalight does the
  action when it arrives.
- If a control already sends the right key by itself, such as a dial that already does the volume, it is left alone.
- The keypad knows positions on a keyboard, not letters. Tapalight looks them up in the keyboard layout you are using,
  and again when you change it.
- The keypad can send only one key together with Ctrl, Shift, Alt and Win. Tapalight sends a shortcut with more, or
  with F13 to F18.
- F19 to F24 are taken from *every* keyboard while they are in use. If another program has one of them, the
  window says so and the other controls keep working.
- **Quit Tapalight before using a keypad configurator.** Saving there while Tapalight runs could make the
  temporary keys permanent.
- Pausing the lights does not pause the keys.

## Dictation

Hold the key, speak, let go. Tapalight uses the AI app's own dictation, leaves the text in the message box for
you to read and send, and never presses Enter. Each app has to be ready for it:

| App | What to set up | What is sent |
|---|---|---|
| Claude desktop | In Claude, open **Settings**, **Desktop app**, **Quick write** and turn on **Dictate anywhere** | Right Ctrl, held, by the keypad |
| Codex | Nothing, unless you changed its dictation shortcut | Ctrl+Shift+D, once to start and once to stop, by Tapalight |
| Claude Code in a terminal | Turn on `/voice` | Space, held, by the keypad |

**Why the keypad sends Claude's key itself:** Claude ignores a key press that a program makes. On 2026-12-23, with one
real keypad, words appeared in Claude while the keypad sent Right Ctrl, and nothing happened when a program did. So
the control has Right Ctrl only while Claude is in front. **Going to Claude therefore takes one press, and dictating
the next**, which you hold. The shortcut for Claude must be one that the keypad can send; the settings refuse any
other.

If you use other shortcuts in those apps, set the same ones with **Set up...** beside the action: choose the
AI tool there, and its shortcuts and notes are shown. **OK** stores what you changed for every tool, and **Cancel**
none of it. Do not give Codex's system-wide dictation the same key as Claude's. If no AI app or terminal is in
front, Tapalight first goes to the one chosen there: the session that needs you, the app used last, Claude or
Codex. What Tapalight itself holds down or has started ends after 5 minutes at most. Pressing another key whose
action Tapalight handles ends dictation. **Stop** also cancels a pending dictation while the app opens. The app
may still come forward. Stop sends Esc where it normally would.

The control assigned to **Dictate** has its own light during dictation. The tray menu also says what the
shortcut is doing.

| Light | Meaning |
|---|---|
| Steady cyan | Tapalight is waiting for the app, or the real shortcut is ready for your second press in Claude. The second-press cue lasts up to 5 seconds. |
| Pulsing cyan | The shortcut is held, or Tapalight sent the start tap and the key is still held. |
| Steady amber | Tapalight still owes the app a stop tap or key release. Return to the app and release any modifiers. |
| Usual lighting | The cue has ended. Check the app to confirm the microphone stopped. |

The cues describe the shortcut. Tapalight never accesses the microphone and cannot confirm that the app is
listening. Windows can report a held shortcut from another keyboard too. Tapalight checks only the shortcut
it lent for dictation and ignores brief taps. While a cue is showing, a sweep pauses and the other lights
keep their status colour. A lighting preview or pause takes precedence over the cue.

If you leave Codex while you hold the key, Codex may go on listening after you let go. Tapalight stops it if you
come back to Codex within a minute. After that, look whether it is still listening.

## If the temporary keys do not work

You can give the keypad the same keys for good with the SayoDevice configurator:

1. Quit Tapalight, then unplug the keypad and plug it in again.
2. Delete `keys.json` in `%LOCALAPPDATA%\Tapalight`. Otherwise Tapalight may take the keys you are about to set for
   its own temporary ones, and put the old ones back.
3. Set these with no modifiers, save them there, and start Tapalight again.

| Control | Key |
|---|---|
| Right key | F19 |
| Middle key | F20 |
| Left key | F21 |
| Dial press | F22 |
| Dial turned left | F23 |
| Dial turned right | F24 |

Set only the controls you want actions for. Tapalight sees that they already send the right key, does each action
itself and writes nothing to them. The one exception is dictation: while Claude is in front it still has to lend the
control Claude's key. They then do nothing useful while Tapalight is closed.

## What it changes

- **Your keypad:** its lighting, and the keys you have chosen actions for. Neither is ever saved to it, so
  unplugging and replugging should restore it (seen for the left key). Your own lighting is also put back when idle,
  paused, asleep or quit, and your own keys when asleep, signed out or quit. Don't press *Save* in a keypad
  configuration app while Tapalight is running.
- **Your settings:** hook entries in Claude's `settings.json` and Codex's `hooks.json`, added beside your
  own. A backup is made beside the file, with the date and time in its name, before every change.
  *Disconnect* or uninstalling removes the entries.
- Tapalight stores your choices, connections and a copy of your lighting and keys in `%LOCALAPPDATA%\Tapalight`.
  Saved layout names and assignments go in `config.json`, including any shortcut, file or address you gave
  an action. Chat nicknames and request labels stay in memory and are omitted from Windows notifications.
- **Your privacy:** Tapalight sends nothing off your PC and logs neither events nor what your keys do. It does not
  look for which AI tools or other programs are installed: the list of tools is the same on every PC, and of each
  it reads only the settings file its hooks go in, to see whether it is connected. While Codex is connected it also
  reads `config.toml` beside that file: when Codex asks for permission, to see who is to answer, and while the
  settings window is open, to see whether you have trusted the hooks. It never writes to that file. It registers
  only F19 to F24 as hotkeys. To lend the right key it also asks which program is in front,
  which keyboard layouts there are, whether a key it lent is down and whether Ctrl, Shift, Alt or the Windows key is
  held. To bring an AI app or a terminal to the front it looks through the open windows for one, by the program's
  name, and before it opens a link it asks Windows whether any app opens such links. The hook passes on event names, tool
  names, IDs and the name of the folder a chat works in, never prompts, commands, file paths or replies. Of the
  folder's path it passes on the last part only, which Tapalight keeps in memory, writes to no file and puts in no
  Windows message. IDs are shortened, except for the two that a link to a chat needs: a Codex session's, and the one
  that Claude's desktop app gives a chat, which the hook takes from the variable `CLAUDE_CODE_HOST_SESSION_ID`. Cursor reads Claude's `settings.json` too and runs the hook as its own. By
  its documentation, which now calls the app Grok Build, what it hands a hook has `cursor_version` in it, and the hook
  then passes on nothing.

## Size

Measured on one Windows 11 PC, with 0.4.0 (the hook's time with 0.2.0):

| | |
|---|---|
| Installer | 2.3 MB |
| Tapalight's installed files (programs and licences) | 0.96 MB |
| Private memory, idle, settings window never opened | about 2.3 MB |
| Private memory after the window has been closed | about 2.9 MB |
| Hook program, one run | about 11 ms |

The install folder is larger than Tapalight's own files because it also holds the uninstaller. Memory was
measured on a copy using the pretend keypad.

## Known limits

- Amber stays on until an approved command finishes; neither app reports the approval itself.
- Codex does not report a declined approval either. Amber then goes when Codex starts its next command, 10 seconds or
  more after it asked, or ends its turn, which looks like "Finished". So does a question asked in plain text.
- Codex tells Tapalight of a request before anyone has looked at it, and not who will. If its `config.toml` leaves
  requests to Codex's own reviewer (`approvals_reviewer = "auto_review"`), Tapalight shows amber only for one that is
  still open after 5 minutes: one that is waiting for you after all, or an approved command that takes that long. In a
  chat that you have set to ask you instead, amber therefore comes 5 minutes late.
- Whether you have trusted the hooks is read from Codex's own record in `config.toml`. Tapalight can see that a hook
  was trusted, but not whether it has changed since. If Codex asks about a hook again, the row can say "Connected"
  while Codex does not run it. The row does not wait for `SessionEnd` and `Interrupt`, which Codex before 0.150 does
  not both know. If you trusted the hooks only in a Codex profile (`codex --profile`), or Codex ever keeps that record
  in another form, the row says "Waiting" until Tapalight first hears from Codex.
- Codex starts the hook through a shell, which can add noticeably more than the figure above to each tool
  call; this has not been measured in Codex itself.
- If another program saves Claude's or Codex's settings file within a couple of milliseconds of your
  **Connect** or **Disconnect**, that save can be overwritten. The `.bak` file made at that moment holds the
  content from before it.
- Windows ignores keys that Tapalight sends to a program that runs as administrator, so those actions do nothing
  there, and no message says so.
- If Tapalight crashes or is ended from outside while the keypad has a lent key, the keypad's keys may do nothing until
  you start Tapalight again or replug the keypad. When it starts and finds them so, a short Windows message says so
  once, if Windows shows it. Nothing is said if only a shortcut or media key was left, if the keypad had its own keys
  back by then, if `--quit` or the installer gave the keys back first, or for as long as Tapalight has something else to
  report about what the keypad's keys are set to. A version before 0.3.2 does not know a lent shortcut as its own, so
  before going back to one, quit Tapalight or replug the keypad.
- A window that does not tell Windows its keyboard layout, as some consoles do not, may get the letters of another.
- Dark windows need Windows 10 2004 or later; older ones stay light. In the dark, the status line of the tray menu is
  Windows' own dim grey (a contrast of 2.7 to 1; the settings window says the same in full), and the small black arrow
  beside the brightness bar of the colour dialog is hard to see.
- **Open an AI app** can start Claude and Codex only as they are packaged today; if the app is already open, it is
  brought to the front.
- The settings window is 947 pixels high at 150 % scale, which a 1080-pixel-high screen has room for above the
  taskbar. At 175 % on such a screen it is within a few pixels of fitting, one way or the other (worked out, not
  tried); at 200 % its bottom buttons are out of sight. Up to 0.5 it was lower and fitted at 200 %.
- Accept, Stop and Switch mode go by which program is in front, not by what it is showing. Accept presses Enter in
  an AI app or a terminal whatever is asked there, and in VS Code and Cursor wherever the focus is: in a file it
  starts a new line. Dictation and Switch mode do not work in those two.
- A terminal is known by the program its window belongs to, and by nothing it shows: Windows Terminal, the Windows
  console, WezTerm, Alacritty, mintty (Git Bash, MSYS2, Cygwin) and ConEmu (Cmder), and any window that PowerShell or
  the Command Prompt makes itself. One that shows another computer, over SSH say, counts all the same. In any other
  terminal, Accept and Stop only say where they do work. When Go to the session goes to a terminal, it brings the one
  used last to the front (or one kept always on top), whichever the chat is in: look before you press Accept. While a
  terminal is in front the Dictate key is a held Space unless you set another, whatever runs there.
- A key pressed while Tapalight is still opening something is done when that is finished, or is lost. Accept then
  presses nothing if more than half a second has passed. Stop is treated differently. If Windows hands Tapalight the
  press during the opening, Stop acts at once, as at any other time. If Windows keeps the press until the opening is
  finished, Stop acts then, late, on whatever is in front by that time, which may be the window that has just opened.
- Tapalight goes to one chosen Claude chat by a link and an id that Claude's desktop app does not document, and that any
  update of it may end. The link was tried by hand on 2026-12-25, with version 19.56994.1 of the app: it went to the
  chat from another one, and with the app minimised. A hook that runs when you send a message was seen to be given the
  id, with Claude Code 2.1.355. Without the id Tapalight can only open Claude's link to the chats that need you, or
  bring the app forward; if that is already in front, going to a chat that is not waiting can only say so.
- In the list of chats the name is that of the folder the chat works in, so a Git worktree shows its own name.
  A chat that Tapalight has heard nothing from since it started is absent. The letters that distinguish similar
  chats do not appear in Claude or Codex.
- A finished chat leaves the list when its light clears: after 2 minutes, unless you set more.
- A key that the keypad sends by itself, such as Copy, does not close the list. A dial's press that keeps its own function
  cannot choose from it.
- "Needs you" can last until an approved command ends. With **Always**, an alert can arrive for a command
  that you approved within 5 seconds and that is still running. Use [Request reminders](#tray-menu) to
  quiet that request.
- A dial that does the volume may change it by a step if it is turned at once after the list comes, before the keypad has
  been lent the other key. A press of it that the keypad does by itself, such as **Enter** from **Keyboard**, may still
  go out in that moment too, and always does if there was no chat to show, as nothing is lent then.
- The list cannot be clicked. Announcements of the highlighted chat still need checking with a Windows
  screen reader.
- A Claude chat in a terminal has no such id. Going to it while it waits opens Claude's desktop app if it can, and else,
  as for any chat in a terminal, brings forward the app or the terminal used last. If that terminal was itself opened by a
  chat in Claude's desktop app, the chat in it may carry that one's id, and going to it then opens that one.
- If two people are signed in to Windows on one PC, only the first Tapalight to start runs; the other one says that its
  port is taken, and ends. The first then hears the AI tools of both, so the names of the folders that the other person's
  chats work in may show in its list.
- Another program that runs the hooks in Claude's `settings.json`, as Devin does by its documentation, is shown as
  Claude.

## What is unverified

The tests use a pretend keypad and temporary settings folders. By hand, on one real keypad, 0.2 has been seen
to show blue, pulsing amber and green, and then to put the owner's lighting back on quit. On the left key of the
same keypad a separate test, not Tapalight itself, has seen that it accepts F21 without saving it, that a tap and a
hold can be told apart, and that unplugging the keypad brings the owner's own key back. On 2026-12-23 another such
test gave the middle key Right Ctrl, unsaved: Claude listened while it was held and the words appeared. With Right
Ctrl from a program nothing happened. Then 0.3.2 itself was tried, with dictation on the middle key: Claude wrote the
words, a press in a browser brought an AI app forward, letting go in another app left no Ctrl down, the dial still did
volume and mute, and after quitting the key played and paused as before. Except as said here, none of the following
has been tried or seen.

Seen on 2026-12-24 with 0.6.1 on that keypad, by a script that only listened, with Claude in front: Accept pressed
Enter, Stop pressed Esc, the middle key sent Ctrl by itself, and the dial turned the wheel both ways and arrived when
pressed. What Claude made of them was not noted.

Tried on 2026-12-24 with 0.6.2 on that keypad, and reported to work: the message that says why a key did nothing, the
dial's longer scroll, and Accept and Stop in an AI chat in VS Code or Cursor. Which of the two editors, and which chat
in it, was not noted; other AI chats in them may treat Enter and Esc differently.

New in 0.8:

- Holding the dial for chat actions and changing layouts on a physical keypad.
- How the list and the alert on **Status lights** look on a Windows PC.
- All of it on a real keypad: the list, how soon after a press the dial moves in it, and that a dial that does the volume
  does so again afterwards.
- Going to a chat from the list for real, with Claude behind another program, or after Claude was started again; and to a
  Codex chat.
- The list over a program in full screen, on a second screen of another scale, and in real high contrast.
- The message of the alert and its sound: the tests see only which chats Tapalight means to tell of.
- That Claude's id for a chat comes with every hook: it was seen with one.
- The folder's name after a chat has moved to another folder.

Keys, new in 0.7.2:
- Stop pressed while Tapalight opens something for real. Whether Windows hands the press over during the opening or
  only after it is not known for a file, a link or an app, nor where the Esc then lands. Only the tests' pretend
  opening was tried.
- Whether what is being opened still comes to the front after a Stop pressed meanwhile.
- The message about keys left lent: all of it on a real keypad, and the message itself anywhere. The tests see only that
  the app knows of such keys. Not known: whether Windows shows it when Tapalight starts with Windows, during Do not
  disturb, in the first hour of a new Windows account or after a Windows upgrade, or behind another message; and whether
  the keypad still has lent keys after the PC was restarted or switched off.

Keys, new in 0.7.1:

- Accept with a modifier held on a real keyboard, and with the keypad's own key held to dictate.
- A late Accept with real keys: that the time Windows gives a press is the moment it was made.
- Git Bash's window and ConEmu: nothing was tried in either. In Git Bash, Claude Code may need winpty to run at all,
  and Switch mode and Dictate there are not known to work.

Keys and dial, new in 0.6:

- All of it on a real keypad: Accept in Claude, in Codex and in a terminal, and that holding it presses Enter once;
  Switch mode; the layout offered. That an AI app takes an Enter that a program sends as it takes yours has not been
  seen either; Stop's Esc is sent the same way.
- Whether Claude's and Codex's own apps have a key that switches mode. Neither is given one.
- The new page with a screen reader, in a real high-contrast scheme, and at 175 % or 200 % scale. The tests look at
  pictures of it in light and dark at 125 %, tell it that high contrast is on, and check its size at 100 and 150 %.

Keys and dial, since 0.3:

- Copy, paste, your own shortcuts and other keys lent by 0.3.2 on a real keypad, and a lent key on any control but
  the middle one. The dial tried did volume and mute by itself, so nothing was lent to it.
- How long the keypad takes to change its key when Claude comes to the front; it was not measured.
- Zoom with a real keypad, and Stop anywhere but in VS Code or Cursor.
- Dictation in Codex or a terminal, and that the message box has the focus after going to a session. Codex's
  shortcut was read from the installed app and is not documented.
- The links to sessions. The one for a Claude session that needs you is not documented; without a working link
  Tapalight brings the app to the front.
- Unplugging the keypad while a key is held, and sleep and sign-out with a real keypad.
- Setting the keys with the SayoDevice configurator instead.
- The settings window with a screen reader or in high contrast.
- Dark windows: the change when Windows itself is switched, any Windows but one Windows 11 PC, 200 % scale,
  the dialogs that choose a file or folder, and a message with Windows' larger text size. The tests tell a test copy
  that the setting has changed, and look at pictures of all its other windows in light and dark, at 125 %. At 100 and
  150 % they look only at the first page of the settings window, with 20 tools, in the dark.
- Sweeps as the app shows them: on a real keypad they were tried with a trial script only. Whether a sweep stays in
  step over hours, and how it looks after sleep or replugging, has not been seen.
- The two links in **About**, which the tests only record. With more AI tools than the two there are, the window has
  been tried only in a test build with 20, 18 of them invented.

The lights and the program, not tried with 0.2 either:

- Red (failed), a colour you have changed, **Try**, and unplugging the keypad while it is lit.
- Choosing a colour in the colour dialog, the tray icon, its tooltip and the first-run balloon.
- Restoring around sleep, sign-out and shutdown.
- **Start with Windows.**
- The installer's windows and error prompts (it was trialled silently), and its refusal to install or uninstall
  while Tapalight is still running. 0.3.1 has been upgraded to 0.3.2 on one PC; uninstalling 0.3 has not
  been tried.
- Codex hooks on a real Codex, including whether it keeps trusting them after an upgrade.
- New in 0.7: the row that waits for Codex, against a real Codex. The names of the places in Codex are from its own
  page on hooks, read on 2026-12-24, and were not looked up in the app. **Open Codex** in the message was only
  recorded by the tests, not used.
- New in 0.7.1: the mark for Cursor is from its documentation, which gives it for Cursor's own hooks and does not say
  what a hook from Claude's file is given. It was tried with made-up input only. If Cursor leaves it out there,
  Cursor is still shown as Claude.
- New in 0.7.1: the fuzzing of what an AI tool hands the hook was tried on Windows with a small random driver only.
  GitHub's fuzzer has since run it, on 2026-12-25, and found nothing. In 0.8 the target has changed, and has not run
  there since.
- New in 0.7.2: the fuzz target for Codex's `config.toml` readers was written on Windows, where the compiler used for
  Tapalight refuses `-fsanitize=fuzzer`. Its rules were tried there by the unit tests, on a few
  inputs and on readers made wrong on purpose, and by a small random driver over almost 6 million inputs, some 300,000
  of them under AddressSanitizer and UndefinedBehaviorSanitizer. GitHub's fuzzer has since run it, on 2026-12-25, and
  found nothing. There it runs with a stand-in for Windows' reading of UTF-8.
- Failed turns and terminal (CLI) sessions of Claude Code.

## Building and checking

The README has the commands. `build.ps1` also makes `build\Tapalight-many.exe`, the app with 20 tools, for the tests
of a long list. It is not shipped. One group of the tests with the pretend keypad can be run alone, such as
`python -I tests/e2e.py build\Tapalight.exe pad` for chat actions, nicknames and saved layouts.
The script lists the names. The version is in
`src/app/version.h` alone.

### Checks on GitHub

Every change is built and tested there: the unit tests, the real app with a pretend keypad, a CodeQL security scan,
fuzzing of the readers that SECURITY.md names, and an OpenSSF Scorecard. A tag `v*` builds the installer there and
drafts a release with its checksum and signed build provenance. [SECURITY.md](../SECURITY.md) has the details.

### Adding an AI tool

Everything about a tool is in its own files in `src/tools`, but for its fuzz target, if it has one; nothing in
`src/app`, `src/actions` or `src/core` names one, but for the part that reads the settings of 0.3.0. To add a tool that
takes hooks in a JSON settings file:

1. Write its two files, as `codex.h` and `codex.cpp` are. The first holds its id for the hook program, and the marks of
   any other program that runs its hooks. The second says where its settings file is, which events to ask for and what a
   hook entry looks like. It may also describe the tool's desktop app (its programs, links and dictation shortcut) and
   its dictation key in a terminal.
2. Add a line for it in `list.h` and one in `all.cpp`.

The window, the actions and the dictation settings then offer it, and leave out what the tool does not have. Tools whose
apps are the same program share one dictation shortcut for it. A tool with another kind of settings file also gives its
own functions to connect, disconnect and look (see `tool.h`).

A tool that reads a file of its own that is not JSON gives those readers rules and a fuzz target of their own, as
`src/tools/codex_rules.h` and `fuzz/fuzz_codex.cpp` are, and a line in `.clusterfuzzlite/build.sh`.
