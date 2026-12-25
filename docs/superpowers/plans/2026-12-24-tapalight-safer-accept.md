# Tapalight 0.7.1: safer Accept, a checked hook, more terminals. Implementation plan

> **For agentic workers:** REQUIRED SUB-SKILL: use superpowers:subagent-driven-development or
> superpowers:executing-plans to carry this out task by task. Steps use checkbox (`- [ ]`) syntax.

**Goal:** build what is worth building now of proposals 1 to 5, in seven small commits, with nothing that needs
the keypad or a real AI app to build and unit-test.

**Architecture:** no new file and no new type. Accept gains two refusals inside `accept()`; the hook's reader gains
one list of field names that mean "another program"; the fuzz target gains the hook's reader; the terminal list
gains names. Each tool's knowledge stays in its own file.

**Tech stack:** C++20, LLVM-MinGW, the project's own test harness (`tests/native/check.h`), libFuzzer on GitHub.

**Spec:** the paper of proposals from other open-source keypad software of 2026-12-24, which is kept outside the repository: its Group 1 (proposals 1 to 5). Its line
numbers are for 0.6.2. This plan is drawn against **0.7.0, branch `trust-guide`, head 17da5b7**, and every line
number below is for that commit.

**How it was made:** five planners each read the 0.7.0 code and drafted one proposal; five sceptics checked every
claim in the drafts against the code and the other programs' own documentation (112 confirmed, 43 corrected, 8 wrong,
5 could not be checked); three reviewers then read all five together for order, safety and scope. Nothing was
built, run or changed.

## What reading 0.7.0 changed

| Proposal | As proposed | What the code and the sources say | In this plan |
|---|---|---|---|
| 1 Send keys safely | Five parts | Two are real and small. One (Stop) must not refuse, by your own rule. Three have no real gap. | Tasks 2 and 3; Stop waits for your answer |
| 2 Hook entries that can be updated | 80 to 120 lines | 0.7.0 already gives each event its own entry. Nothing is out of date today except Codex's two time limits on PCs connected by 0.6.2 or older, which only makes Codex print a remark. Your own `hooks.json` is already current. A sound build is about 200 lines. | Held, with a smaller design ready |
| 3 Two entry fixes | Codex timeout, Claude `onFailure` | Codex's is already in 0.7.0 (`src/tools/codex.cpp:42-57`). Claude's is not needed: Tapalight writes the form without a shell, and Claude Code's own page says a tool call then goes ahead when the hook fails. An unknown key could cost an older Claude Code every hook in the file. | Task 1: one comment |
| 4 Only Claude Code speaks as Claude | Marks for Grok and Devin | Cursor (now documented as Grok Build) can be told by a field in what it hands the hook. Devin can only be told by an environment variable known from its documentation alone, and a wrong one would leave the real Claude Code dark. The hook's reader is not fuzzed. | Tasks 4 and 5; Devin held |
| 5 More terminals | Six names | All six names are confirmed. Tabby has SSH built in, which is against the proposal's own rule; Tabby, Hyper and Rio are common words as file names. | Task 6: Git Bash and ConEmu |

## Global constraints

- Work on a new branch cut from 17da5b7 in its own worktree: `git worktree add .worktrees/<name> -b <name> 17da5b7`,
  run from the main checkout. Never from `main`, which is 0.6.2.
- This work is **0.7.1**. 0.7.0 stays the name of what is installed on the owner's PC.
- Build and unit-test with `.\build.ps1 -TestsOnly` from the worktree. One test alone: `build\tests.exe <part of its name>`.
- Warnings are errors. Lines stay under 120 columns. Comments are short plain sentences that say why.
- Shared code names no tool (`tests/native/tools_tests.cpp:37-56` checks it). The settings window gains nothing.
- Printed promises change in the commit that changes the behaviour. In `docs/details.md` anchor every edit by the
  quoted text beside it, never by line number, and never rewrite a sentence another task added.
- `README.md` is not touched by any task.
- No keyboard hook is added: `SECURITY.md` promises there is none.
- No code of another project is copied, so `THIRD-PARTY-NOTICES.txt` is not touched.
- Ask the owner before: running `tests/e2e.py` (it opens Tapalight's test windows), installing, any keypad trial,
  pushing, releasing.

## Review focus

Inputs no task's tests reach, most likely first. Each is pinned by a trial at the end, because `src/app/world.cpp`
is deliberately not in the unit tests.

1. Dictate is held (the keypad itself sends Right Ctrl) and Accept is pressed: Enter must go, with no "modifier
   held" message. Trial 2.
2. A modifier goes **up** while Accept is still held: Windows may or may not send a second hotkey, which would be a
   second Enter. Trial 3.
3. A press made with real keys while Tapalight is busy: that the time Windows gives it is the moment it was made.
   If not, a late Accept presses Enter as today. Trial 5.
4. Claude Code started inside a Git Bash window: by default Git for Windows needs `winpty` or its pseudo-console
   option for that to run at all. Trial 4.
5. The fuzz target's first compile on Linux happens only on GitHub.

---

### Task 1: say why Claude's entry has no shell

**Files:** Modify `src/tools/claude_code.cpp:17` (comment only).

- [ ] **Step 1:** replace the comment `// The exec form: no shell reads the path.` with:

```cpp
// The exec form: no shell reads the path. It is also what lets a tool call go on when this program cannot be run:
// where Git Bash is missing, Claude Code from 2.1.299 may stop the call if a hook that goes through a shell fails
// (its page on hooks, read on 2026-12-24). So no "onFailure" is written, which older versions do not know.
```

- [ ] **Step 2:** `.\build.ps1 -TestsOnly`. Expected: `0 failed`.
- [ ] **Step 3:** commit. Subject: `Say why Claude's hooks are written without a shell`

### Task 2: Accept presses nothing while a modifier is held

**Files:** Modify `src/actions/ai.cpp:121-122` (one text), `src/actions/ai.cpp:146-151` (`accept`),
`src/app/version.h` (`TL_PATCH` 0 to 1), `docs/details.md`. Test `tests/native/action_tests.cpp`.

**Interfaces:** Consumes `World::modifierHeld()` (`src/actions/action.h:40`), `Memory::notice`, `Recorder::modifier`
(`tests/native/recorder.h:36`). Produces `kAcceptHeld` in `ai.cpp` only.

- [ ] **Step 1: write the failing test**, after `Accept_sends_one_Enter_to_an_AI_app_a_terminal_or_an_editor_only`:

```cpp
TEST(Accept_presses_nothing_while_a_modifier_is_held) {
    Rig r;
    r.world.inFront = at::claude;
    r.world.modifier = true;  // with Shift it would be a new line, with Ctrl or Alt another answer
    CHECK(r.pressed("ai-accept").empty());
    CHECK(noticeOf(r) == "Accept does nothing while Ctrl, Shift, Alt or the Windows key is held. Let go of it and "
                         "press Accept again.");
    r.world.modifier = false;
    CHECK(r.pressed("ai-accept") == tapped("Enter"));
    CHECK(noticeOf(r) == "");
    r.world.inFront = at::none;  // where it works is said first
    r.world.modifier = true;
    CHECK(r.pressed("ai-accept").empty());
    CHECK(noticeOf(r) == "Accept works only while an AI app, a terminal, VS Code or Cursor is in front.");
}
```

- [ ] **Step 2:** `.\build.ps1 -TestsOnly`. Expected: `FAIL Accept_presses_nothing_while_a_modifier_is_held` on its
  first CHECK, and the script throws `failed with exit code 1`.
- [ ] **Step 3: implement.** Beside `kNoChat`: `constexpr const char *kAcceptHeld` with the text above, split over
  two lines. In `accept(const Call &)` the order is: not `answers(front)` gives the existing text; else
  `call.world.modifierHeld()` gives `kAcceptHeld`; else the tap. Comment on the new branch:
  `// With one of them Enter is another key: a new line, or another answer.` Do not touch `stop` or the hotkeys.
- [ ] **Step 4: docs and version, same commit.** `src/app/version.h`: `TL_PATCH 1`. In `docs/details.md`:
  - Above the paragraph that begins "0.6.2 says why when a key can do nothing", a new paragraph:
    `0.7.1 keeps Accept from pressing Enter while you hold Ctrl, Shift, Alt or the Windows key. None of it has been tried on a real keypad or with a real AI app.`
    Later tasks add their sentence before "None of it has been tried".
  - After "Holding the key does not repeat it.": `While you hold Ctrl, Shift, Alt or the Windows key it presses nothing and says so: with one of them Enter is another key.`
  - Before "Keys and dial, new in 0.6:", a list headed `Keys, new in 0.7.1:` with the bullet
    `- Accept with a modifier held on a real keyboard, and with the keypad's own key held to dictate.`
- [ ] **Step 5:** `.\build.ps1 -TestsOnly`. Expected: `0 failed`.
- [ ] **Step 6:** commit. Subject: `0.7.1: Accept presses nothing while Ctrl, Shift, Alt or the Windows key is held`

### Task 3: Accept ignores a press that Tapalight got to late

Why it is real: the thread that owns the hotkeys also does the actions. While it is inside a call that opens
something (`src/app/world.cpp:162-171`) and the shell runs no loop of its own, a press waits in the queue and is
acted on when the call returns, stamped with the time of handling (`src/app/hands.cpp:136-138`). "Go to the
session" then Accept is that sequence.

**Files:** Modify `src/actions/action.h:113-120` (`Call`), `src/app/hands.h:34`, `src/app/hands.cpp` (a helper below
`seconds()`, `Bindings::pressed`, `case WM_HOTKEY`), `src/actions/ai.cpp` (`accept`), `docs/details.md`.
Test `tests/native/action_tests.cpp` (the `Rig` at :19-38 and one test), `tests/native/hands_tests.cpp` (two tests).

**Interfaces:** Produces `double Call::waited = 0;` as the LAST member of `Call`, with its default, so that every
braced `Call` (`hands.cpp:62-63`, `:89`, `tests/native/hook_tests.cpp:250`) compiles unchanged. Produces
`void Bindings::pressed(int key, double now, double waited = 0);`.

- [ ] **Step 1: write the failing tests.**
  - `action_tests.cpp`: `Rig` gains `double waited = 0;` and `call()` passes it last. New test
    `Accept_presses_nothing_for_a_press_that_waited`: Claude in front; `waited = 0.6` gives an empty log and the
    notice `"Tapalight was busy when you pressed Accept, so it pressed nothing. Press it again if you still mean it."`;
    `waited = 0.5` gives `tapped("Enter")`; `waited = 60` with `"ai-stop"` gives `tapped("Esc")` and no notice.
  - `hands_tests.cpp`, with the Bindings tests: `Bindings_pass_on_how_long_a_press_waited`: left key is
    `ai-accept`; `pressed(kLeft, 10, 0.6)` logs only `tell <that notice>`; `pressed(kLeft, 11, 0.1)` and
    `pressed(kLeft, 12)` each give `tapped("Enter")`.
  - `hands_tests.cpp`, at the end, modelled on `Hands_put_off_what_arrives_while_something_is_being_opened`
    (:532-559): `Hands_know_how_long_a_press_lay_waiting`. Claude is in front; from `chosen()` the left key is changed to
    open `C:\x` and the middle key to `ai-accept` (the right key is Stop already); `inside` sleeps 700 ms without
    looking at messages; post `WM_HOTKEY` for left, middle (Accept) and right (Stop) one after another, with no
    sleep between; wait 900 ms. Expected log: `open C:\x`, `tell <that notice>`, `down Esc`, `up Esc`. Then
    `Sleep(600)` and a **sent** press of Accept must give `tapped("Enter")`: a press another thread sends never lay
    in the queue.
- [ ] **Step 2:** `.\build.ps1 -TestsOnly`. Expected: the compiler stops at the extra member and the third argument.
- [ ] **Step 3: implement.** `Call` and `pressed` as above. In `hands.cpp`, below `seconds()` (given whole, as no
  test without Windows decides it):

```cpp
// How long the message being handled lay in the queue, in seconds. One that another thread sent never lay there.
double waitedInQueue() {
    if (InSendMessage()) return 0;
    const LONG waited = static_cast<LONG>(GetTickCount() - static_cast<DWORD>(GetMessageTime()));
    return waited > 0 ? waited / 1000.0 : 0;  // its clock may be a tick ahead of ours
}
```

  `case WM_HOTKEY` passes `waitedInQueue()` as the third argument. In `ai.cpp`: `constexpr double kTooLate = 0.5;`
  with the other constants, `kAcceptLate` beside `kAcceptHeld`, and in `accept` the order becomes front, then
  `call.waited > kTooLate`, then modifier, then the tap. `stop` and every other action ignore `waited`.
- [ ] **Step 4: docs, same commit.** In `docs/details.md`:
  - Status paragraph, before "None of it has been tried": `It also keeps Accept from pressing Enter when Tapalight was busy for more than half a second after you pressed it.`
  - After the Task 2 sentence at Accept: `It also presses nothing, and says so, if Tapalight was busy for more than half a second after you pressed it, as it can be while it opens something.`
  - Known limits, after the bullet that begins "Accept, Stop and Switch mode go by which program is in front":
    `- A key pressed while Tapalight is still opening something is done when that is finished, or is lost. Accept then presses nothing if more than half a second has passed. Stop presses Esc late, or not at all: press it again.`
  - `Keys, new in 0.7.1:` gains `- A late Accept with real keys: that the time Windows gives a press is the moment it was made.`
- [ ] **Step 5:** `.\build.ps1 -TestsOnly`. Expected: `0 failed`; the new thread test takes about a second and a half.
- [ ] **Step 6:** commit. Subject: `Accept ignores a press that Tapalight got to more than half a second late`

### Task 4: fuzz what an AI tool hands the hook

`SECURITY.md` says the hook's messages are fuzzed. What the app reads from the hook is; the hook's own reader of
what an AI tool gives it (`src/hook/message.h`) is not, and it is the more exposed of the two.

**Files:** Modify `fuzz/fuzz_parsers.cpp` (first comment, includes, a block after `tl::parseEvent(text);`),
`SECURITY.md:28-29`, `.github/workflows/fuzz.yml:3-4`, the comments at `src/hook/message.h:2` and
`src/tools/hook_tool.h:1-2`. Test `tests/native/hook_tests.cpp`. No change to `.clusterfuzzlite/build.sh`: both
headers include standard headers only.

**Interfaces:** Consumes `tl::hook::message(std::string_view, const tl::HookTool &)`, `tl::kHookTools`,
`tl::parseJson`, `tl::parseEvent`. Produces nothing.

- [ ] **Step 1: write the test** `whatever_it_is_given_the_hook_says_nothing_or_one_plain_object`. It has no
  failing phase: it lets the fuzzer's five conditions be tried on the PC. For every tool in `kHookTools` and each of
  these inputs: `""`, `"{}"`, `"[1,2]"`, a plain Stop event, one with a doubled `session_id`, one whose values hold a
  quote, a space and a line break, one with `background_tasks` holding `{}`, a number and a string, and one with
  text after the object. For every output that is not empty:

```cpp
CHECK(out.size() <= 4 * input.size() + 64);  // an empty task of two bytes becomes "unknown"
CHECK(std::ranges::all_of(out, [](char c) {
    return isalnum(static_cast<unsigned char>(c)) || std::string_view("_.:-\"{}[],").find(c) != std::string_view::npos;
}));
auto json = parseJson(out);
REQUIRE(json && json->kind == Json::Kind::Object);
const auto event = parseEvent(out);
CHECK(event.has_value() == (json->find("hook_event_name") && json->find("session_id")));
CHECK(!event || event->tool == tool.id);
```

- [ ] **Step 2:** `.\build.ps1 -TestsOnly`. Expected: `0 failed`. If it fails, stop and report: do not loosen it.
- [ ] **Step 3: implement.** `#include "hook/message.h"` in the fuzz target, and after `tl::parseEvent(text);` a
  loop over `tl::kHookTools` that calls `tl::hook::message(text, tool)` and calls `std::abort()` on any of the five
  conditions above. Extend the file's first comment to name "what an AI tool hands the hook". Add to the two header
  comments that the fuzz target on Linux includes them too, so nothing of Windows may go in.
- [ ] **Step 4: printed promises, same commit.** `SECURITY.md`: the list in brackets becomes
  `(JSON settings files, what an AI tool hands the hook, the hook's messages, the keypad's replies)`. The comment in
  `fuzz.yml` likewise.
- [ ] **Step 5:** `g++ -std=c++20 -Isrc -fsyntax-only fuzz/fuzz_parsers.cpp` prints nothing; `.\build.ps1 -TestsOnly` gives `0 failed`.
- [ ] **Step 6:** commit. Subject: `Fuzz what an AI tool hands the hook`

### Task 5: Cursor running Claude's hooks does not speak as Claude

Cursor reads `~/.claude/settings.json` and runs its hooks as its own. What it hands a hook has a top-level
`cursor_version`, which Claude Code never writes and no shell can pass on. So this mark cannot silence the real
Claude Code. Its effect today is small: Cursor's event names are not ones Tapalight acts on, so the visible change is
that the AI tools row no longer shows a false "last event" for Claude.

**Files:** Modify `src/tools/hook_tool.h:9-13`, `src/hook/message.h:88-127`, `src/tools/claude_code.h:7`,
`src/hook/hook.cpp:1-2` (comment), `docs/details.md`. Test `tests/native/hook_tests.cpp`.

**Interfaces:** Produces `std::span<const std::string_view> foreignFields = {};` as the LAST member of `HookTool`,
with its default, so that every `{"x", {}, {}}` compiles unchanged. Produces `tl::claude::kForeignFields`.
`message()` keeps its signature and returns `""` when a top-level name of the input is in `tool.foreignFields`.

- [ ] **Step 1: write the failing tests.**
  - `a_field_that_only_another_program_writes_silences_the_hook`: a test tool
    `constexpr HookTool tool{"other", {}, {}, false, marks};` with `marks = {"made_by"}`. A plain Stop event is passed
    on; the same with `"made_by"` holding a string, `null` or an object, first, last or in the middle, gives `""`;
    with `"made_by"` only inside `tool_input` it is passed on; with `codex::hook` it is passed on.
  - `cursor_running_claudes_hooks_does_not_speak_as_claude`: a payload with `conversation_id`, `session_id`,
    `hook_event_name` `preToolUse` and `"cursor_version":"3.25.9"`, kept in a `constexpr std::string_view` outside
    the macro. `hook::message(theirs, claude::hook).empty()`; not empty for `codex::hook`; and the built hook stays
    silent: `CHECK(!sentBy(theirs));`. A Claude Code payload with `cursor_version` only inside `tool_input` is
    still passed on.
- [ ] **Step 2:** `.\build.ps1 -TestsOnly`. Expected: `excess elements in struct initializer`.
- [ ] **Step 3: implement.** `hook_tool.h`: the member, under the comment
  `// Other programs read this tool's settings file and run its hooks as their own. A name that only they put at the top of the hook's input marks such a run: the hook says nothing.`
  `message.h`: `bool foreign = false;` beside `has_tasks`; first statement of the top-level lambda
  `if (listed(tool.foreignFields, key)) foreign = true;`; the final check gains `|| foreign`; its comment says
  `or is another program's`. `claude_code.h`:

```cpp
// Cursor reads Claude Code's settings file and runs its hooks as its own. It puts cursor_version in what it gives
// every hook: from its documentation, which now calls it Grok Build, read on 2026-12-24.
inline constexpr std::string_view kForeignFields[] = {"cursor_version"};

inline constexpr HookTool hook{"claude", {}, {}, false, kForeignFields};
```

  `hook.cpp`: its first comment gains `and nothing at all when another program that reads their settings runs it`.
- [ ] **Step 4: docs, same commit.** In `docs/details.md`:
  - After "...which the link to that session needs.": `Cursor reads Claude's settings.json too and runs the hook as its own. The hook knows that by the cursor_version in what it is given, and then passes on nothing.`
  - Known limits, after the last bullet: `- Another program that runs the hooks in Claude's settings.json, as Devin does by its documentation, is shown as Claude.`
  - What is unverified, after "...only recorded by the tests, not used.": `- New in 0.7.1: the mark for Cursor is from its documentation and one user's log. It was tried with nothing.`
  - Status paragraph, before "None of it has been tried": `The hook says nothing when Cursor runs it.`
- [ ] **Step 5:** `.\build.ps1 -TestsOnly` gives `0 failed`; the `-fsyntax-only` line of Task 4 prints nothing.
- [ ] **Step 6:** commit. Subject: `The hook says nothing when Cursor runs Claude's hooks`

### Task 6: Git Bash and ConEmu count as terminals

**Files:** Modify `src/app/world.cpp:121-125` (`isTerminal`), `docs/details.md`. `world.cpp` is deliberately not in
the unit tests, so the check is made by the compiler, which `.\build.ps1 -TestsOnly` runs over it.

- [ ] **Step 1: write the check first.** In `isTerminal`, make the list `static constexpr` and follow it with:

```cpp
// programOf() gives lower case: a capital here would never match.
static_assert(std::ranges::none_of(kTerminals, [](std::wstring_view name) {
    return std::ranges::any_of(name, [](wchar_t c) { return c >= L'A' && c <= L'Z'; });
}));
```

  Add `L"ConEmu64.exe"` to the list. `.\build.ps1 -TestsOnly`. Expected: the build stops at the `static_assert`.
  This check was written by reading and has not been compiled. If it does not compile as it stands, move the two
  lists into a header `src/app/programs.h` with `constexpr bool isTerminal(std::wstring_view)` and
  `isEditor(std::wstring_view)` and test them in `tests/native/programs_tests.cpp`, as `src/app/fit.h` is tested.
- [ ] **Step 2: implement.** The list becomes the seven of today followed by `L"mintty.exe"`, `L"conemu64.exe"`,
  `L"conemu.exe"`. Above it: `// Local terminals whose window belongs to a program of a fixed name. Each is a place where Accept presses Enter, so one that only reaches other computers stays out. Also listed in docs/details.md.`
- [ ] **Step 3: docs, same commit.** In `docs/details.md`:
  - Known limits, after the bullet that begins "Accept, Stop and Switch mode go by which program is in front":
    `- A terminal is known by the program its window belongs to, and by nothing it shows: Windows Terminal, the Windows console, WezTerm, Alacritty, mintty (Git Bash, MSYS2, Cygwin) and ConEmu (Cmder). In any other, Accept and Stop say that they do not work there. With several terminal windows open, Go to the session brings the one used last to the front, whichever the chat is in: look before you press Accept. While a terminal is in front the Dictate key is a held Space, whatever runs there.`
  - `Keys, new in 0.7.1:` gains `- Git Bash's window and ConEmu: nothing was tried in either. In Git Bash, Claude Code may need winpty to run at all, and Switch mode and Dictate there are not known to work.`
  - Status paragraph, before "None of it has been tried": `It counts Git Bash's window and ConEmu as terminals.`
- [ ] **Step 4:** `.\build.ps1 -TestsOnly`. Expected: `0 failed`.
- [ ] **Step 5:** commit. Subject: `Git Bash and ConEmu count as terminals`

### Task 7: the whole build, then ask

- [ ] Run the whole `.\build.ps1` (it also makes the installer and checks sizes and local paths). Expected: no error.
- [ ] Ask the owner whether to run `python -X utf8 -I tests/e2e.py build\Tapalight.exe` now: it opens and closes
  Tapalight's test windows for some minutes, with a pretend keypad. A picture test that fails locally is run once
  more; GitHub's run decides.
- [ ] Ask the owner, in one sitting, shortest first:
  1. Start `claude` in a terminal: is there a warning that the hook event `Interrupt` is not known? (The CLI on this
     PC was 2.1.296 when read; that event needs 2.1.335, and 0.6.2 already wrote it.)
  2. Claude in front, Shift held on the keyboard, press Accept: a message, no new line. Then hold Dictate and press
     Accept: Enter goes, no message. The same while Codex listens.
  3. Hold Dictate in Claude, press and **hold** Accept for two seconds in an empty box: count the Enters. One is right.
  4. In a Git Bash window: does `claude` start, does Shift+Tab change mode, does a held Space dictate? Then Accept
     and Stop there with the keypad.
  5. Give the dial's press "Open" a path that answers slowly, press it, then Accept during the wait: a message, no Enter.
- [ ] Write each result into `docs/details.md` under "What is unverified", in one last commit.
- [ ] Ask before pushing. `trust-guide` (0.7.0) has never been pushed, so GitHub's checks have never run on it:
  recommended is `git push -u origin trust-guide` as its own pull request first, then this branch on top.

---

## Waiting for your answer (not built until then)

**A. Stop while you hold Ctrl or Shift.** The proposal said "do nothing and say why", which breaks your rule that
Stop always acts. The sound form: Tapalight lets go of Ctrl and Shift and presses Esc in one `SendInput` call
(`World::tapAlone`, three implementations, about 25 lines). Its real code is run by no unit test, and what the
still-held key does afterwards is not known. Alt would stay as today (Alt+Esc, which Windows keeps). Recommended:
build it last, after trial 3 shows one Enter, with the sentence "Whether Windows then still counts them as held is
not known: let go of them yourself before you press Enter."

**B. A Stop pressed while Tapalight is opening something can be lost.** Found on the way: a hotkey that arrives
while the shell runs its own loop is dropped (`src/app/hands.cpp:172-179`). This is so in 0.7.0 and is against
your rule for Stop. The fix is small once Task 3 is in (the press is put off with its age, so a put-off Accept
refuses itself). Recommended: build it right after Task 3.

**C. Update of hook entries (proposal 2).** Recommended: hold until an entry really changes. If you want it now,
the smaller checked design is four tasks and about 100 lines:
1. `src/core/settings.cpp`: one walk over Tapalight's entries that either reports or writes. Each entry is compared
   with what this version would write **for the program that entry already runs**, so a second copy of Tapalight
   never shows a false update. It is rewritten where it stands, because Codex knows a hook by its place and
   Disconnect then Connect moves it, and any other program's hooks after it.
2. `Tool` gets one pointer for that walk; `Connections` gets `updateReady(tool)` and `update(tool)`, read only while
   the settings window is open, as `accepted()` is.
3. `tool_row_text` says `Update ready`.
4. The row's button. Your choice: the one button reads `Update` while one is ready (about 6 lines; to disconnect you
   update first), or a second narrow `Update` button beside `Disconnect` (about 60 lines, and the row's text gets
   narrow). After an update that Codex will ask about, the message is the firm one with **Open Codex**.

Known limits it would print: Update comes back for an entry changed by hand; each Update leaves a backup file; a
copy of another version offers its own form. To try it on your real Codex you would first set the two limits of 3
back to 5 by hand.

**D. Devin.** Its documentation names a variable set for hooks, and nothing about where that variable is not set.
Recommended: hold until a real Devin hook run has been captured (its input and its variables). Until then Devin is
shown as Claude, and Task 5 prints that.

## Not built, and why

| Part | Why not |
|---|---|
| `"onFailure": "continue"` on Claude's entries | Changes nothing for an entry without a shell. An entry that an older Claude Code judged invalid under `PreToolUse` could switch off every hook in the file. Reopen only on a report of a blocked call that names `tapalight-hook.exe`. |
| Other keys sent as one batch with modifiers released | The keypad itself sends every plain key. Only fallbacks would use it. |
| A second look at the window in front before sending | `accept()` and `stop()` look and send in one statement. There is no gap. |
| Every tap as one `SendInput` call | Changes `World` and what the tests read, for no seen fault. Kept only for Stop, in A. |
| `GROK_HOOK_EVENT` as a mark | What Grok Build's terminal sends is already dropped (`src/core/status.cpp:40`). |
| Tabby, Hyper, Rio | Common words as file names; Tabby has SSH built in. Three names to add when someone asks. |
| A notice for agent-frow, OpenWhispr, CodeIsland | No code is copied. The file lists what the installer includes. |

## Not verified

- Nothing was compiled. Every test, signature and the `static_assert` in this plan was checked by reading only.
- The external facts (Claude Code's hook page and changelog, Codex's source at openai/codex@1c48bf8, Cursor's,
  Devin's, mintty's, ConEmu's and Git for Windows' own pages) were read on 2026-12-24 by the planners and re-read by
  the sceptics. I did not fetch them a third time.
- Whether Claude Code 2.1.299 to 2.1.308 also stopped a call for a hook without a shell is shown nowhere.
- Whether VS Code, with `chat.useClaudeHooks` on, also runs Claude's hooks as its own could not be settled.
