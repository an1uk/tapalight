# Tapalight 0.8.0: a list of sessions on the dial, and an alert. Design and implementation plan

> **For agentic workers:** REQUIRED SUB-SKILL: use superpowers:subagent-driven-development or
> superpowers:executing-plans to carry this out task by task. Steps use checkbox (`- [ ]`) syntax.

**Goal:** find the AI session that needs you in two presses: a key shows the sessions on screen, the dial chooses, a
press goes there. A message can say when one starts to wait.

**Architecture:** the hook passes on two more things, the last part of the folder and Claude's own id for a chat. The
status board keeps them in memory. A small pure class (`Picker`) holds the open list on the keys' thread; a window
that never takes the focus draws it on the window thread. A second pure class (`Alerts`) decides when a session has
waited long enough.

**Tech stack:** C++20, Win32 and GDI, LLVM-MinGW, the project's own tests. No new dependency.

**Base:** `main` at 18f4ffa, which holds 0.7.2. Branch `session-picker`, in its own worktree.

Status: **carried out on 2026-12-25 on the branch `session-picker`**, with unit tests only so far. Built otherwise than
written: the window of the list is made anew at each opening, so that it has the scale of the screen it opens on;
`picker_first` needs no number of rows; the tray takes the alerts that are due from the engine (`takeAlerts`), which keeps
only those that still wait, in place of a count in `Snapshot`. 

Before it was built: Four independent readers tried to refute the first draft against the
code; their 2 blockers, 15 important and 10 minor findings, some found twice, are worked in below.

## Decided by the owner

- Solve finding the session, with an alert (2026-12-25).
- Show the project folder's name: its last part only, kept in memory, never saved (2026-12-25).

## What it does

```
  +- AI sessions --------------------------------+
  | o Codex        my-website     Needs you, 1 min |  <- chosen
  | o Claude Code  stop-not-lost  Needs you, 3 min |
  | o Claude Code  weather-app    Finished         |
  | o Claude Code  notes          Working          |
  +- Turn to choose, press to go ----------------+
```

1. A key or the dial's press gets the new action **Choose an AI session**.
2. The press shows the list. It never takes the focus. The session that began to wait last is chosen.
3. Turning the dial moves the choice, and stops at the ends. The same key, or the dial's press, goes there.
4. The list goes after 4 seconds without a press or a turn. Any other key that Tapalight carries out closes it
   **and does its own action**. Stop always acts, also when it is the dial's press.
5. Order: needs you (newest wait first), finished, failed, working. Rows do not change places while the list is open.
   Newest first because a command you have approved goes on counting as a wait until it ends: longest first would keep
   offering the chat with the long build. "Go to the session that needs you" prefers the newest too.
6. **Alert**, off until chosen: a Windows message once a session has needed you for 5 seconds, once for each wait.

## Approaches weighed

| Way | For | Against |
|---|---|---|
| **List on screen** (chosen) | Everything seen at once; goes to the one you want | A new window; about 700 lines with tests |
| No list: each press goes to the next one waiting | About 60 lines | You jump through chats blindly |
| Names in today's "Step through the AI sessions" | Smallest | Each click of the dial switches window |

## What reading the code settled

| Finding | What follows |
|---|---|
| Nothing Tapalight has today can open a chosen Claude chat; it only has `claude://code/needs-input` (`src/tools/claude_code.cpp`) | Task 0 comes first. If it fails, stop |
| `CLAUDE_CODE_HOST_SESSION_ID` was seen in the environment of a command run by Claude's desktop app on 2026-12-25. A hook is given it as well (Task 0). It is not documented | The hook reads it; without it all stays as today |
| Windows keeps its messages in its own notification history | **The alert never names the folder**, or "never saved" would be untrue |
| Claude's "needs you" lasts until an approved command *ends* (a known limit in `docs/details.md`) | A long command you have already approved looks like a wait. The alert's first choice leaves out a wait whose app you have had in front |
| A dial set to Volume, or to Mute on its press, sends that itself, so Tapalight hears nothing | While the list is open the turn and the press are lent their neutral keys, and get the others back after |
| `Bindings::set` ends a held dictation whenever `taken` changes (`src/app/hands.cpp:39-43`), and the dial getting its key back is such a change | That rule is narrowed in Task 5, or Dictate pressed from the open list would end at once |
| A folder may have any letters in its name; one bad byte would make the app drop the whole message | The hook checks the bytes and leaves out a folder it cannot pass on |
| The short list of choices is full: five actions, "own" and "Something else" (`KEY_CHOICES` is 7) | The action stands under **Something else** in 0.8.0. See question B |

## Global constraints

- As light as possible: no new dependency, thread or process. No file is read or written for the list.
- Shared code names no tool (`tests/native/tools_tests.cpp`); what is Claude's stays in `src/tools/claude_code.*`.
- The folder: last part only, never in a file, a log, a Windows message or `last-error.txt`. (Under `--simulate`
  only, `actions.txt` and the window's text hold it, for the tests.)
- No layout changes, and nothing is on, without the user's click. Nothing here presses Enter.
- Warnings are errors; lines under 120 columns; comments are short and say why.
- Printed promises change in the commit that changes the behaviour. README stays short.
- Ask the owner before: `tests/e2e.py`, installing, any keypad trial, pushing, releasing.

## Review focus

1. Stop pressed while the list is open, and while the chosen chat is being opened: Esc goes out both times.
2. A chat ends, or its status changes, between the last look and the press: the press goes to the row that was shown
   as chosen, or nowhere, never to a neighbour.
3. A folder named with spaces, accents, a trailing separator, `C:\` alone, or invalid bytes.
4. The keypad is unplugged, or the PC sleeps, with the list open: the dial's own key comes back, the list goes.
5. A Claude chat from before the upgrade, with no host id: goes where it goes today.

---

### Task 0: the gate. Does the link open a chosen Claude chat? (owner, 5 minutes)

No code. For a chat in Claude's desktop app whose id is known, run the line, then do what the table says within 10 s:

```powershell
Start-Sleep 10; Start-Process "claude://code/continue?session=<the id of the chat>"
```

| Claude is | Good if | Tried by the owner, 2026-12-25 |
|---|---|---|
| in front, on another chat | it changes to the chat with that id | **works** |
| behind another program | it comes to the front, on that chat | not reported |
| minimised | the same | **works** |

**Second check: is a hook given the id?** With the owner's yes, in an empty test folder: a `.claude/settings.local.json`
with one SessionStart hook that writes only `yes` or `no` to a file there, for whether `CLAUDE_CODE_HOST_SESSION_ID` is
set and begins with `local_`. The owner starts one chat in that folder in Claude's app. Then the folder is removed.
**Answer, 2026-12-25: yes**, from a UserPromptSubmit hook, with Claude's app 19.56994.1 and Claude Code 2.1.355. A
SessionStart hook was not seen to run in that folder: the chat had been moved there, and a move starts no new session.

**The gate is passed.** Only "behind another program" was not reported; it is in the owner's trials.

- [ ] **Step 1:** record the answers and Claude's version in `docs/details.md` in Task 3.
- [ ] **Step 2:** if the first row fails, or the hook is not given the id, **stop and ask**. The list would then reach an exact Codex chat but no chosen
  Claude one, and "each press goes to the next one waiting" is the better thing to build. If only
  the second or third row fails, `goTo` brings the app forward before it opens the link; try that by hand first.

### Task 1: the hook passes on the folder's last part and the chat's host id

**Files:** `src/hook/message.h`, `src/hook/hook.cpp`, `src/tools/hook_tool.h`, `src/tools/claude_code.h`,
`fuzz/fuzz_parsers.cpp`, `tests/native/hook_tests.cpp`, `tests/e2e.py`; words in `README.md`, `docs/details.md`.

**Interfaces, produced:**
- `HookTool` gains, at its end, `const wchar_t *hostVariable = nullptr;` and `std::string_view hostPrefix = {};`.
  Claude: `L"CLAUDE_CODE_HOST_SESSION_ID"`, `"local_"`. Codex: neither, as its session id already goes whole.
- `std::string message(std::string_view input, const HookTool &tool, std::string_view host = {})`
- `inline std::string_view folderOf(std::string_view raw)`: `raw` is the JSON text of `cwd`, escapes and all.
- The message gains `"folder"` and `"host"`, each only if there is something to say.

- [ ] **Step 1: tests that fail**

```cpp
using tl::hook::folderOf;
TEST(only_the_last_part_of_the_folder_is_passed_on) {
    CHECK(folderOf(R"(C:\\work\\my shop)") == "my shop");
    CHECK(folderOf(R"(C:\\work\\shop\\)") == "shop");
    CHECK(folderOf("/home/me/shop/") == "shop");
    CHECK(folderOf(R"(C:\\work\/shop)") == "shop");
    CHECK(folderOf("C:\\\\work\\\\Stra\xC3\x9F" "e") == "Stra\xC3\x9F" "e");
    for (const char *none : {"", R"(C:\\)", "C:", "/", R"(C:\\a\\b\u0041)", R"(C:\\a\\b\n)"}) CHECK(folderOf(none).empty());
    CHECK(folderOf("C:\\\\a\\\\\xC3").empty());                   // no valid UTF-8
    CHECK(folderOf("C:\\\\" + std::string(256, 'a')).empty());    // longer than a folder's name can be
}
TEST(the_host_id_is_passed_on_only_if_it_looks_like_one) {
    const char *in = R"({"hook_event_name":"Stop","session_id":"s"})";
    const auto said = [&](std::string_view host) { return tl::hook::message(in, claude::hook, host); };
    CHECK(said("local_09c7-A1").find(R"("host":"local_09c7-A1")") != std::string::npos);
    for (const auto &bad : {std::string("09c7"), std::string("local_"), std::string("local_a\"b"),
                            "local_" + std::string(65, 'a')})
        CHECK(said(bad).find("host") == std::string::npos);
    CHECK(tl::hook::message(in, codex::hook, "local_09c7").find("host") == std::string::npos);
}
```

  Also change the three tests that hold today's promise. `Sends_only_allowed_fields…` gives `"cwd":"C:\\SECRET\\shop"`
  and expects `"folder":"shop"` and no `SECRET`. `an_ordinary_run_never_forwards_prompt_command_path_or_reply` gives
  `"cwd":"C:\\SECRETPATH\\shop"`, still finds no `SECRET`, and counts 6 members, not 5. In
  `cursor_running_claudes_hooks_does_not_speak_as_claude` the exact text gains `"folder":"p"`.
  The test `Listener` saves, clears and restores `CLAUDE_CODE_HOST_SESSION_ID` as it does `TAPALIGHT_PORT`, and e2e
  takes it out of `self.env`: from a chat in Claude's app the tests would otherwise inherit that chat's id. Add
  `the_built_hook_reads_the_host_id_from_its_variable`, which sets one of its own.
- [ ] **Step 2:** `.\build.ps1 -TestsOnly`. Expected: does not compile, `folderOf` is not declared.
- [ ] **Step 3:** write it. `folderOf` walks the text once: `\\`, `\/` and `/` are separators; any other escape or a
  byte below 0x20 or 0x7F spoils the part it is in; the last part that is not empty is the answer, and nothing if it
  is spoiled, ends in `:`, is longer than 255 bytes or is no valid UTF-8 (a small checker of its own in this file, as
  nothing of Windows may go in). `message` reads `cwd` only at the top of the input. A host needs the tool's prefix
  and then 1 to 64 of `A-Z a-z 0-9 -`. `hook.cpp` reads the variable that the tool names into 80 characters; one
  that does not fit counts as absent.
- [ ] **Step 4:** the fuzz target splits its input at the first newline for this: the first part is the host, as it is
  and with the tool's prefix before it, and the rest is the JSON. It cuts the text `,"folder":"..."` out of the message
  **as it was sent** (writing it anew would add spaces) and holds the rest to today's rule about characters; the
  folder must have no `/`, `\`, `"` or control character. The size rule becomes `4 * size + 400`. The twin of this test
  in `hook_tests.cpp` gets inputs with a `cwd`. Compile the target here with `g++ -std=c++20 -Isrc -c`; only GitHub
  can run it.
- [ ] **Step 5:** words. README, Privacy: "From an AI tool it is told event names, tool names, IDs and the name of the
  folder a session works in, without the rest of the path. Never prompts, commands, file paths or replies." The same
  in `docs/details.md`, with: "The folder's name is kept in memory only, and is not in any message Windows shows. For
  Claude it also passes on the id that Claude's desktop app gives a chat, from the variable
  `CLAUDE_CODE_HOST_SESSION_ID`." The sentence that all ids but a Codex session's are shortened then excepts this one
  too.
- [ ] **Step 6:** `.\build.ps1 -TestsOnly`. Expected: 0 failed. Commit: `The hook passes on the folder's last part, and
  Claude's id for a chat`.

### Task 2: the status board remembers them, and since when a session waits

**Files:** `src/core/status.h`, `src/core/status.cpp`, `tests/native/status_tests.cpp`.

**Interfaces, produced:**
- `Event` gains `std::string folder, host;`.
- `SessionInfo` gains, at its end, `double since = 0, asked = 0; std::string folder = {}, host = {};`.
  - `since`: when it took on the status it shows. For a wait: when that wait was first shown, never before the change
    to Attention, and not moved by later requests or by answers to some of them. The board keeps it in `Session`. A
    request that is held back (`quietFor`) and still shows as Working leaves `since` at the start of that work.
  - `asked`: when the newest request that now shows was first shown; `since` if the wait has none. The alert goes by
    this, so that a new request behind an approved long command is told as well.

- [ ] **Step 1: tests that fail**, each in the words of its name:
  - `a_session_has_the_folder_of_its_last_prompt`: SessionStart `a`, then UserPromptSubmit `b`: `b`. PreToolUse with
    `c` changes nothing. With nothing known yet, PreToolUse with `c` gives `c`.
  - `a_sub_agent_does_not_move_its_chat`: an event with an agent never sets the folder.
  - `a_message_without_a_folder_or_host_keeps_what_is_known`.
  - `a_wait_is_counted_from_when_it_was_first_shown`: request at 10, a second at 20: `since` is 10 and
    `asked` 20. The first is answered: `since` stays 10. With `quietFor = 300` at 10, at 200 it is Working since that
    work began, and at 311 `since` and `asked` are 310. A wait known only from a Notification at 10: both are 10.
  - `a_folder_that_no_hook_of_ours_sends_is_not_kept`: over 255 bytes, or with a control character. Anyone on this PC
    can send to the port.
- [ ] **Step 2:** run. Expected: does not compile. **Step 3:** write it. **Step 4:** run: 0 failed.
- [ ] **Step 5:** commit: `The status board knows each session's folder, and since when it waits`.

### Task 3: go to the exact Claude chat

**Files:** `src/tools/tool.h`, `src/tools/claude_code.cpp`, `src/actions/ai.cpp`, `src/actions/action.h`,
`tests/native/action_tests.cpp`, `docs/details.md`.

**Interfaces, produced:**
- `AiApp` gains `const char *hostLink = nullptr;`. Claude: `"claude://code/continue?session="`.
- `void goTo(const Call &call, const SessionInfo &session);` in `action.h`: opens it. If its app is
  already in front and there is no link, the notice is that of "Step through the AI sessions" ("The app or terminal of
  that chat is already in front. Tapalight cannot show the chat itself.").

- [ ] **Step 1: tests that fail**
  - `a_chat_with_a_host_id_is_opened_by_it`: for each status, the log is
    `link claude://code/continue?session=local_1`.
  - `without_a_host_id_a_claude_chat_goes_where_it_did`: `link claude://code/needs-input` if it waits, else
    `forward claude`.
  - `a_host_id_that_may_not_go_into_a_link_is_not_used`: `local_a&b`.
  - `a_codex_chat_still_goes_by_its_own_id`.
  - `a_finished_chat_chosen_while_another_waits_does_not_say_that_none_waits`.
- [ ] **Step 2–4:** run (fails), write, run. In `openSession` the order is `hostLink`, `sessionLink`, `waitingLink`.
  `safeSessionId` checks the id again. `attention()` keeps its own two notices, which are true only for
  the most pressing session; `stepSessions` can call `goTo`. Dictation's "the session that needs you" gains
  it as well, through `openSession`.
- [ ] **Step 5:** `docs/details.md`: replace the limit "Claude has a link to the chats that need you, but none to any
  other one…" by what Task 0 showed, with date and Claude's version, that the link is not documented, and that a chat
  in a terminal still brings forward the terminal used last.
- [ ] **Step 6:** commit: `Go to the exact Claude chat, by the id its app gives it`.

### Task 4: the open list, without a window

**Files:** create `src/actions/picker.h`, `src/actions/picker.cpp`, `tests/native/picker_tests.cpp`.

**Interfaces, produced:**

```cpp
struct PickerView {
    std::vector<SessionInfo> rows;
    size_t chosen = 0;
    double now = 0;  // for how long each has waited
};
class Picker {
public:
    bool open(std::vector<SessionInfo> sessions, double now);  // false, and stays closed, if there are none
    bool isOpen() const;
    void turn(bool right, double now);  // stops at the ends
    // Statuses and times are brought up to date in place, new sessions go last, and those that have gone are taken
    // out. If the chosen one has gone it closes.
    void refresh(const std::vector<SessionInfo> &sessions);
    bool expired(double now) const;     // 4 seconds after open() or the last turn()
    std::optional<SessionInfo> close(); // the one that was chosen
    PickerView view(double now) const;
};
```

- [ ] **Step 1: tests that fail**
  - `the_newest_wait_comes_first_and_is_chosen`: waiting since 30, 10, 20 and one finished: 30, 20, 10, finished.
  - `finished_comes_before_failed_and_failed_before_working`, the newest first in each.
  - `the_choice_stops_at_both_ends`.
  - `rows_keep_their_places_while_it_is_open`: the second row finishes and a new one waits: same order, new one last.
  - `it_closes_if_the_chosen_one_has_gone`, and `the_choice_stays_on_its_session_if_one_above_it_has_gone`.
  - `it_ends_four_seconds_after_the_last_turn`: `refresh` does not count as a touch.
  - `with_no_session_it_does_not_open`.
- [ ] **Step 2–4:** run (does not compile), write, run. **Step 5:** commit: `A list of sessions to choose from`.

### Task 5: the keys work the list

**Files:** `src/actions/action.h`, `src/actions/ai.cpp`, `src/app/hands.h`, `src/app/hands.cpp`, `src/app/engine.h`,
`src/app/engine.cpp`, `src/app/world.h`, `src/app/world.cpp`, `src/app/main.cpp`; tests `recorder.h`,
`action_tests.cpp`, `hands_tests.cpp`, `engine_tests.cpp`.

**Interfaces, produced:**
- Action `{.id = "ai-choose", .name = L"Choose an AI session", .caption = L"Choose chat", .kind = Kind::Key}`, in the
  group AI, not common. Its press only opens `call.memory.picker`, or leaves the notice
  `kNoChat`. `Bindings` sees that it has opened; `Bindings` alone calls `showPicker` and `goTo`.
- `Memory` gains `Picker picker;`.
- `World` gains `virtual void showPicker(const std::optional<PickerView> &view) = 0;`; nothing hides it. `Recorder`
  logs `list <rows> <chosen>` and `list closed`; so does the simulated world, in `actions.txt`.
- `Engine::setPicking(bool)`, called by both real and simulated worlds when the list comes and goes.
- `realWorld` and `simulatedWorld` gain a last argument
  `std::function<void(const std::optional<PickerView> &)> pick`.

**Rules in `Bindings`:**

| While it is open | What happens |
|---|---|
| the dial turns | the choice moves; the turn's own action is not done |
| the key that has `ai-choose`, or the dial's press unless its action is `atOnce` or "own" | closes, then `goTo` |
| any other key that reaches Tapalight | closes, then its own action |
| a key that the keypad sends by itself (Copy, Mute, Dictate with Claude in front) | does its action; the list goes in its own time, as Tapalight does not hear it |
| `tick`, every 250 ms | `refresh`, then close if expired |
| other key choices, an observer (the settings page), `kRelease` (sleep, sign-out), the end | closes |

  A change of `taken` alone must **not** close it: lending the dial its neutral key is such a change. Nor may it end a
  hold: with the same `keys`, `Bindings::set` releases only if the held control's own bit has gone from `taken`. The list is
  closed before `goTo` runs, as the shell may hand over a Stop meanwhile. `Hands` polls at 250 ms while it is open.

- [ ] **Step 1: tests that fail**
  - `the_dial_moves_the_choice_and_does_not_scroll`: no `wheel` in the log.
  - `the_same_key_or_the_dials_press_goes_to_the_chosen_one`.
  - `Stop_closes_the_list_and_acts`, on a key and on the dial's press.
  - `Accept_closes_the_list_and_acts`.
  - `two_quick_presses_go_to_the_newest_wait`.
  - `lending_the_dial_its_key_does_not_close_the_list`: `set` with the same keys and another `taken`.
  - `dictation_begun_from_the_open_list_goes_on_when_the_dial_gets_its_key_back`. In the present test
    `Bindings_let_go_of_what_is_held`, the case `kAll & ~1u` becomes one that drops the held key's own bit.
  - `the_list_goes_by_itself_and_when_the_keys_change`.
  - `Stop_acts_while_the_chosen_chat_is_being_opened`: as the 0.7.2 test for an opening.
  - engine: `the_dial_sends_its_neutral_key_while_the_list_is_open`: turn set to `volume`
    and press to `media-mute`; `setPicking(true)` makes the three send F22, F23 and F24 and be in `keysTaken`; `setPicking(false)` and `stop()` give the first back.
  - engine: `a_dial_that_keeps_its_own_turn_or_press_is_left_alone`.
  - Put `ai-choose` in the list of `Action_ids_are_unique_and_every_action_is_whole`.
- [ ] **Step 2–4:** run (does not compile), write, run. In `wishesNow`, while picking, each of the dial's three controls that has a wish
  also gets `neutralKey(key)` in `keys` and as `now`; the other keys stay listed, so that `keys.json` still knows them.
- [ ] **Step 5:** if the dial's turn is "own", `Bindings` opens the list and tells "To move in this list,
  give the dial's turn an action in Tapalight's settings." Test: `it_says_so_if_the_dial_cannot_move_the_choice`.
- [ ] **Step 6:** commit: `Choose an AI session with the dial`.

### Task 6: the window

**Files:** create `src/app/picker_window.h`, `src/app/picker_window.cpp`; modify `src/app/labels.h`,
`src/app/labels.cpp`, `src/app/main.cpp`; test `tests/native/labels_tests.cpp`, `tests/e2e.py`.

**Interfaces, produced:**

```cpp
struct PickerRow { std::wstring tool, folder, state; };                       // labels.h
PickerRow picker_row(const SessionInfo &session, double now);
size_t picker_first(size_t rows, size_t chosen, size_t shown);                 // the row at the top
class PickerWindow {                                                          // the window thread's alone
public:
    PickerWindow(HINSTANCE instance, bool simulated);
    void show(const std::optional<PickerView> &view, const Looks &looks);
};
```

- [ ] **Step 1: tests that fail** for the words: "Needs you, under 1 min", "Needs you, 3 min", "Needs you, 2 h",
  "Finished", "Failed", "Working"; no folder: "folder not known"; a tool this version does not know: its id.
  `picker_first`: (3, 2, 8) is 0; (12, 0, 8) is 0; (12, 9, 8) is 2; (12, 11, 8) is 4.
- [ ] **Step 2–3:** write it. Class `Tapalight.Picker`; `WS_POPUP`, `WS_EX_NOACTIVATE | WS_EX_TOPMOST |
  WS_EX_TOOLWINDOW`; shown with `SW_SHOWNOACTIVATE`; `WM_MOUSEACTIVATE` answers `MA_NOACTIVATE`. In the middle of the
  work area of the screen that has the window in front, at that screen's scale, in Windows' message font. At most 8
  rows, and the rest scrolls with the choice. Drawn in a buffer, in the colours of `pictureColours()`, so dark and high
  contrast follow: call `followTheme` when it is made, hand its messages to `themeMessage`, and call `refreshTheme` before
  each opening, as the app may have had no window yet. The dot has the status's colour, and the words say the status too. Long names end in "…", never
  the state. The window's text is "AI sessions", as any program can read it; with `--simulate` it is its
  rows, one a line, the chosen one beginning with `> `.
- [ ] **Step 4:** `main.cpp`: `Told` keeps the last view under its mutex and posts `kPick` (`WM_APP + 3`) to the window
  of events. The view is copied when that is handled, not taken out as `said()` does: two quick turns post two, and an
  empty one means closed. `Tray` gains `const Looks &looks() const`, for the colours now in force. With `--simulate` the window is shown too, for the tests.
- [ ] **Step 5:** e2e, a group `picker`: three sessions are sent through the real hook with folders; a press shows the
  window; its text has the names in order; `GetForegroundWindow` is what it was; a turn moves the `> `; a second press
  hides it and `actions.txt` ends with the right link; it goes by itself after 4 seconds; it fits its screen; it is dark if `theme.txt` says so and no
  other window was opened; no file
  in the data folder but `actions.txt` holds the folder's name. **Ask before running it.**
- [ ] **Step 6:** commit: `Show the list of sessions on the screen`.

### Task 7: the alert

**Files:** create `src/core/alerts.h`, `src/core/alerts.cpp`, `tests/native/alerts_tests.cpp`; modify
`src/core/config.*`, `src/app/engine.*`, `src/app/tray.*`, `src/app/labels.*`, `src/app/window.cpp`,
`src/app/app.rc`, `src/app/resource.h`; tests `config_tests.cpp`, `engine_tests.cpp`, `labels_tests.cpp`, `tests/e2e.py`.

**Interfaces, produced:**

```cpp
enum class AlertWhen { Off, Away, Always };  // config.h; "Alert": "off" | "away" | "always", and "AlertSound": bool
class Alerts {                               // alerts.h
public:
    // The sessions to tell of now: each once for each SessionInfo::asked, 5 seconds after it.
    // atHand: whether the app of that session, or a place it may run in, is in front.
    std::vector<SessionInfo> look(const std::vector<SessionInfo> &sessions, double now, AlertWhen when,
                                  const std::function<bool(const SessionInfo &)> &atHand);
};
std::wstring alert_text(const std::vector<SessionInfo> &waiting);  // labels.h; never a folder
void Tray::say(const std::wstring &text, bool later = false, bool sound = false);
```

- **Away** (the choice to name first): not told if its app was in front at any moment since it asked, as you
  may have answered. A session with a host id is in the desktop app, so only that app counts. For any other a terminal or an
  editor counts too, as nothing says what runs in it. **Always**: told whatever is in front.
- `say` gets `later = true`: the default is "now or never", and each wait is told once only. While there is no tray icon
  nothing counts as told, as with `keysNews`. The words are made of all told of since the tray last looked.
- Nothing while the lights are paused. Windows leaves it out during Do not disturb, sound and all.
- Words: "Claude Code needs you." and, for several, "3 AI sessions need you."

- [ ] **Step 1: tests that fail:** `told_once_five_seconds_into_a_wait`; `an_answer_within_five_seconds_tells_nothing`;
  `a_new_wait_is_told_again`; `a_second_request_in_the_same_wait_is_told_too`,
  also if the app was in front for the first only; `away_is_not_told_if_its_app_was_in_front_meanwhile`;
  `an_editor_in_front_does_not_hush_a_chat_of_the_desktop_app`, but does one without a host id; `always_is_told_all_the_same`;
  `off_tells_nothing_and_forgets_nothing_it_should_tell_later` (turned on during a wait: told once);
  `the_words_never_hold_the_folder`; config: both values are read, written and default to off and no sound, and an
  unknown word is off; engine: a paused engine alerts nobody.
- [ ] **Step 2–4:** run, write, run. The engine looks in each step, and asks for the app in front only if some session
  waits and the choice is Away. `Snapshot` gains `unsigned alerts = 0; std::vector<SessionInfo> alerted;`; `Tray`
  tells when the number has changed. Sound is Windows' own for messages: without `NIIF_NOSOUND`.
- [ ] **Step 5:** settings page **Status lights**, under the note on sweeps, so the window does not grow:
  "Tell me when a session needs me" (`IDC_ALERTLABEL` 114, at 11, 164), a list `IDC_ALERT` 115 (at 129, 162, 124 wide)
  with **Never**, **When its app is not in front**, **Always**, and a tick box **With a sound** `IDC_ALERTSOUND` 116
  (at 129, 179), dimmed for Never. **Defaults** leaves both alone. The list is named for screen readers in
  `nameButtons`. e2e checks that they are on that page only, are stored, and are readable in the dark.
- [ ] **Step 6:** commit: `Say when a session has waited for you, if asked to`.

### Task 8: version, documents, the whole build

- [ ] **Step 1:** `src/app/version.h`: 0.8.0. `docs/details.md`: what is new, the action, the alert, and under Known
  limits and What is unverified the lines below. README: one row or sentence, no more.
  - The name is that of the folder the chat works in, so a worktree shows its own name. Two chats in one folder differ only
    by status and time.
  - A finished chat leaves the list when its light clears, after 2 minutes unless you set more.
  - A key that the keypad sends by itself does not close the list. A dial's press that keeps its own function cannot choose.
  - "Needs you" lasts until an approved command ends, in the list and in **Always**.
  - A chat in a terminal brings forward the terminal used last.
  - A dial that does the volume may change it by a step if turned at once after the list comes.
  - The list cannot be clicked, and screen readers do not read it out.
- [ ] **Step 2:** `.\build.ps1`. Expected: 0 failed, files under 2 MB, installer under 4 MB.
- [ ] **Step 3:** one fresh review of the whole branch. **Step 4:** ask to run `tests/e2e.py`.
- [ ] **Step 5:** report, and ask before installing, pushing or releasing.

## Trials for the owner, with 0.8.0 installed

1. Give the dial's press **Choose an AI session**. With two Claude chats waiting: press, turn, press. Right chat?
2. The same with a Codex chat, with Claude behind another program, and with Claude minimised.
3. Type in another program with the list open: do your letters still go there?
4. Turn set to Volume: does the list move, and is the volume right afterwards?
5. Press Stop with the list open in a terminal with letters typed: they go, and so does the list.
6. The alert, each choice, for half a day. How often is it wrong because a command you approved is still running?
7. After a restart of Claude, does an older chat still open by its link?

## Waiting for your answer

Each has a default that is built unless you say otherwise.

**A. When to alert.** *Default: off, with "When its app is not in front" named first.* If all your chats are in
Claude's window, that choice says nothing while you are in another of its chats, nor after you leave Claude if it was in
front for a moment since the chat asked. "Always" does, but it also speaks up
for each approved command that runs for more than 5 seconds.

**B. Where the action stands.** *Default: under "Something else", and no layout changes.* Once the trials pass it could
take the place of "Go to the session that needs you" in the short list and in the recommended layout. People who
already use that layout would keep what they have.

**C. The dial's press goes to the chosen chat, whatever its action.** *Default: yes, but for Stop and "Keep its own
function".* Otherwise a list opened from
another key would be left by a press of the dial.

**D. Finished chats.** *Default: the list shows what the lights know, so a finished chat is gone after 2 minutes, or up to
60 if you set that.* A chat that ended by asking you something in plain text counts as finished. Keeping finished chats
in the list for an hour while the light still clears after 2 minutes is about 30 lines more.

## Not built, and why

| Part | Why not |
|---|---|
| The chat's title | Claude's documentation gives hooks one only for a title you set yourself; Codex gives none |
| The folder in the alert | Windows would keep it |
| Clicking a row, search, pinning | Three keys and a dial are the point; add if missed |
| Finding the right terminal window or tab | Needs process ids, and reaches the window, never the tab |
| Prompts in the same list | A good next step; `Picker` is kept small, not made general for it |
| Answering requests from the list | Tapalight would have to read commands |
| Opening the list by itself as the alert | It would cover your work, and ignore Do not disturb |

## Not verified

- **Nothing here was built.** A reader compiled a trial of `folderOf` and the hook's message, outside the repository,
  and the two tests written out in Task 1 passed on it. All else was checked by reading only.
- That the link and the variable of Task 0 last: both are undocumented and may change with any update. The link with
  Claude behind another program, and the variable in hooks other than UserPromptSubmit, were not tried.
- How long the keypad takes to be lent the dial's neutral key.
- What a hook's `cwd` is after Claude moves to a worktree or changes folder.
- That a message without `NIIF_NOSOUND` makes a sound on every PC: Windows' settings decide.
