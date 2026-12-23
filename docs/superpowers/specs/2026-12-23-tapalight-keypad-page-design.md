# Tapalight 0.6.0: a "Keys and dial" page that starts from the keypad

Adds to `2026-12-22-tapalight-keys-design.md`. It replaces one line there: "There is no 'approve' action" (see
Accept below). Lines marked **(call)** were decided by the author, not the owner.

## Why

The owner asked on 2026-12-23 to "consider how current 'vibe coding' key pads with around 3 buttons and a dial
work with ai coding tools", and for a plan that "brings those options to the fore/makes the most common default".
They added: "I am concerned a long list of options is not easy for the average user to work through", and
"perhaps a graphical representation of the keypad would help improve the settings layout and make configuration
more clear to the user".

Until now the page is five rows, each a list of every action (23 for a key, 10 for turning the dial), written
"Group: action". Every control starts as "Keep its own function", and one button sets a suggested layout.

## What such keypads do

Read on 2026-12-23 from the makers' pages and reviews of the Ulanzi Vibe Key (3 keys and a knob), VibeKeys,
Keychron F4 HE, OpenAI's Codex Micro, Dune, Gavel and the Stream Deck profiles for Claude Code and Cursor.

| Rank | Function | Usual control | Key in Claude Code | In Tapalight before |
|---|---|---|---|---|
| 1 | Accept, confirm | a key, sometimes the dial's press | Enter | only "Keyboard: Enter", with a warning |
| 2 | Reject, stop | one key | Esc | "Stop" |
| 3 | Voice, held to talk | a key | Space held, after `/voice` | "Dictate (hold to talk)" |
| 4 | Scroll | turning the dial | the mouse wheel | "Scroll" |
| 5 | Switch mode (plan, accept edits) | a key or a switch | Shift+Tab | missing |
| 6 | Switch session | turning the dial | none | "Step through the AI sessions" |

The programs that set these keypads up, where reviewers found them easy (Codex Micro, Keychron Launcher), do three
things: they show a picture of the keypad to click on, offer a layout for the whole keypad first, and give each
control a short list of named actions. The order of the three keys is not the same from one keypad to the next.

## Decided by the owner (asked on 2026-12-23)

- **Accept is added, and guarded.** It sends Enter only while an AI app or a terminal is in front. Elsewhere the
  key does nothing.
- **The layout is offered first, and takes one click.** Nothing on the keypad changes before that click.
- **The layout:** left key Accept, middle Dictate, right Stop or reject; turning the dial scrolls, pressing it goes
  to the session that needs the user.

## Goals
- The functions of the table lead the page: in the layout offered, and at the top of each control's list.
- A user chooses for one control from six or seven lines, not from twenty-three.
- A picture of the keypad shows what every control does now, and is how a control is chosen.

## Non-goals
Layouts for each app in front, hold and double-press actions (as in 0.3). The colours of the status lights in the
picture. A key for "decline" apart from "stop": one Esc does both in the tools Tapalight knows.

## Anti-goals
- A layout applied without the user's click.
- An Enter that repeats while a key is held, or that reaches an app that is no AI app and no terminal.
- A page that shows a layout as if it were on while it is not.

## Approaches
1. **A picture to click, a layout first, a short list for each control (chosen).** It is what the easiest of the
   keypads' own programs do, and it needs no change to what is stored.
2. Keep the five rows and put the common actions first in each list. Rejected: the list stays as long as it is,
   and nothing shows the keypad.
3. A wizard that asks about one control after another. Rejected: five questions before anything works, where one
   click can do it **(call)**.

## Actions

Each action says in its own file what a keycap shows for it (its caption) and whether it is common: its place in
the short list, or none. So the page has no list of favourites of its own, and a new action takes one line.

- **Accept or send (Enter)**, `ai-accept`. Tapalight sends one Enter for each press, and only with an AI app or a
  terminal in front, as Stop sends its Esc. The keypad is never lent Enter for it: a key the keypad sends repeats
  while it is held, and a held Accept would approve one thing after another. Under the list it says: "Accept
  presses Enter, in an AI app or a terminal only. Read what it approves."
- **Switch mode**, `ai-mode`. The key is in the tool's own file, for its app and for a terminal, as its dictation
  key is. Only Claude Code in a terminal has one so far: Shift+Tab, from its documentation. An app
  that has none gets nothing. In a terminal the tool is the one heard from last of those that have such a key, as
  for dictation, and with none heard from the first that has one: so far every terminal gets Shift+Tab, whatever
  runs in it **(call)**.
- **Stop** is now shown as "Stop or reject (Esc)". Its id stays `ai-stop`.
- The plain "Keyboard: Enter" stays, with its warning, for those who have chosen it.

| | The short list, in this order |
|---|---|
| A key, or the dial's press | Accept or send, Stop or reject, Dictate, Go to the session that needs you, Switch mode |
| Turning the dial | Scroll, Step through the AI sessions, Volume |

After these come "Keep its own function" and "Something else", which has every other action in one list.

## Layouts

| Layout | Left | Middle | Right | Dial press | Dial turn |
|---|---|---|---|---|---|
| Vibe coding (recommended) | Accept | Dictate | Stop | Go to the session | Scroll |
| Sessions and volume | Go to the session | Dictate | Stop | Mute | Volume |
| My keypad's own keys | own | own | own | own | own |

"Sessions and volume" is what "Use suggested layout" set before. Which layout is in force is worked out from the
five actions and not stored, so `config.json` is as it was. "Custom" is shown while the keys match none.
Choosing a layout keeps the dictation shortcuts, as the two buttons did.

## The page

```
 Layout  [Vibe coding (recommended)                        v]
 .----------------------------------------------------------.
 |  +--------+  +--------+  +--------+      .-- <  > --.    |
 |  |        |  |        |  |        |     /  ( Go to   \   |
 |  | Accept |  |Dictate |  |  Stop  |     \   session) /   |
 |  +--------+  +--------+  +--------+      [  Scroll  ]    |
 '----------------------------------------------------------'
 Press a key to find it here. One that still sends its own key is not shown.

 Left key
  (o) Accept or send (Enter)       ( ) Go to the session that needs you
  ( ) Stop or reject (Esc)         ( ) Switch mode
  ( ) Dictate (hold to talk)       ( ) Keep its own function
  ( ) Something else   [                            v] [Set up...]
 Accept presses Enter, in an AI app or a terminal only. Read what it approves.
 Changes are temporary: quitting Tapalight brings your own keys back. ...
```

- **The picture** has the three keys and the dial, whose ring is the turn and whose middle is the press. Each shows
  its caption; the ring is too narrow for a word, so the turn's stands on a plate at the foot of the dial, which is
  part of the same button. A click on one chooses it, and so does pressing it on the keypad, which also lights it
  for a second as a row was lit before. They are real buttons, so the keyboard and screen readers reach them: "Left
  key: Accept or send (Enter)". Tab comes to the one chosen and the arrow keys go from one to the next.
- **The choices** under it are for the control chosen, in two columns that are read downwards, so that the window
  still fits a small screen. One that is chosen applies and is stored at once; one that the arrow keys only pass on
  their way is not taken until they rest.
- **"Something else"** is under both columns, with every other action in one list beside it.
- **Dictate applies without a dialog**, with each tool's own shortcut; "Set up" opens the dialog. An action that
  cannot work without an answer (a shortcut of the user's own, what to open, which AI app) still asks at once.
- **The offer.** If the window opens while every control is still its own, the page shows the picture with the
  captions of the layout offered, drawn as not in force, the line "Not on yet. This is the layout most people use
  with AI coding tools." in the place of the list of layouts, and two buttons under the picture: "Use this layout"
  and "Choose my own". The choices are not shown meanwhile. Either button leads to the page above; only the first
  changes anything. Neither is the window's default button: Enter in this window presses what has the focus, on
  every page, and a default here would be pressed from the other two.
  Choosing "My keypad's own keys" later does not bring the offer back until the window is opened again **(call)**.
- The focus stays with what is being set. A radio button that gets the focus without being the one marked tells
  its window that it was clicked, and Windows gives the focus back to where it was each time the window returns to
  the front. So when the control being set changes, by a key pressed on the keypad say, the focus goes from a choice
  to the choice now in force, and from a control of the picture to the one now selected. Found in review: without
  this, coming back to the window gave a key the action the focus had been left on.
- The page is 36 dialog units higher than the five rows were. The other pages grow with it, and the list of AI
  tools shows more rows. With the choices one under the other it was 71 higher. As built the window is 947 pixels
  high at 150 %, which a 1080-line screen has room for; at 175 % there it is within a few pixels of fitting, one
  way or the other (worked out from the sizes at 100, 125 and 150 %, not tried), and at 200 % it does not fit, as
  it did up to 0.5.
- Colours are those of the dark windows while Windows is dark, and Windows' own otherwise: a cap is drawn as a box
  to type in is, so in high contrast its edge and words are the ones the user's scheme keeps readable.

## Structure
- `src/actions/action.h`: `caption` and `common` on an action. `src/tools/tool.h`: `modeKey` on a tool and its app.
- `src/core/config.h`: `layouts()` and `layoutOf()` in place of `suggestedKeys()`.
- `src/app/keypad_shape.h`: where the picture's parts are, for a size, with no window in it so that tests reach it.
- `src/app/keypad_picture.{h,cpp}`: the picture, built as the list of AI tools is: a window of its own kind that
  holds real buttons and hands their clicks on.
- `src/app/keys_page.{h,cpp}`, `app.rc`, `labels.{h,cpp}`: the page and its words.

## Checking
- Native tests: Accept sends one Enter to an AI app or a terminal only, and nothing on release; Switch mode sends
  the tool's own key or nothing; the short lists are whole and have room on a keycap; each layout is found again
  and a custom one is not; the picture's parts lie inside it and apart from each other.
- `tests/e2e.py` with a pretend keypad: the offer and its two buttons, a click on each cap, each line of the list,
  "Something else" and its dialogs, a press on the keypad, the scales, the dark and light colours, 20 tools.
- By eye with `--simulate`, then on the owner's keypad with their agreement: Accept in Claude, in a terminal and
  in Codex, and nowhere else; that holding it sends one Enter; Scroll; Switch mode.

## Not verified
- That Enter sent by a program is taken by each AI app as the user's own. Stop's Esc is, in the same way.
- Whether Claude's and Codex's own apps have a key that switches mode. Neither is given one until that is seen.
