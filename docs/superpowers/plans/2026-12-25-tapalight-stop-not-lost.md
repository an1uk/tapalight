# Tapalight 0.7.2: Stop is never ignored, a notice for keys left lent, Codex's readers fuzzed

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or
> superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Status of this plan:** nothing is built. Every line of code below was checked by reading the code of 0.7.1, and
type-checked in copies kept outside the repository (the project's flags, `-fsyntax-only`). Nothing was linked, run,
installed or pushed: every "FAIL" and "PASS" below is a trace by reading, not something seen.

**Goal:** three small changes that each mend a promise Tapalight already makes: Stop always acts, your keys are only
lent, and what is read from outside is fuzzed.

**Architecture:** (1) An action can say it may be done while another is still under way; only Stop says so, and the
keys' thread then does it at once inside the shell's own message loop instead of dropping the press. (2) The first
whole look at the keypad notes a control that still sends its neutral key from an earlier run; once the keys are right
again the tray says so once. (3) Codex's two readers of `config.toml` get rules in a header of Codex's own, asked by
a second fuzz target on GitHub and by the unit tests on Windows.

**Tech stack:** C++20, Win32, LLVM-MinGW; the project's own test harness (`tests/native/check.h`); ClusterFuzzLite.

**Spec:** there is no separate design document. This plan rests on proposal 17 of the paper of proposals
(`tapalight-oss-proposals.md`, kept outside the repository), item B of the 0.7.1 plan
(`docs/superpowers/plans/2026-12-24-tapalight-safer-accept.md`), the follow-up the 0.7.1 review left (the unfuzzed
readers), and the owner's rules under Global Constraints, which are binding.

**Base:** a new local branch `stop-not-lost` in the worktree `.worktrees/stop-not-lost`, cut from `safer-accept`
(0.7.1, commit `2287769`). If the 0.7.1 trials add a commit to `safer-accept` first, cut from that instead. This
plan is filed as the branch's first commit (Task 0), as the 0.7.1 plan was.

## In plain words

| | Today (0.7.1) | 0.7.2 |
|---|---|---|
| **Stop** | A key pressed while Tapalight is opening something can be dropped, Stop included. | If Windows hands Tapalight the press during the opening, Stop presses Esc at once. |
| **Keys left lent** | If Tapalight was ended from outside, the keypad's keys do nothing until it runs again, and nothing ever says why. | When Tapalight next starts and finds such keys, it puts them right as before and says so once, beside the clock. |
| **Fuzzing** | Codex's `config.toml` readers are the one named exception in `SECURITY.md`. | They have a fuzz target of their own, and `SECURITY.md` names exactly which readers are fuzzed. |

What 0.7.2 does **not** do:

- A Stop that Windows keeps in the queue until the opening is finished still acts late, as in 0.7.1. On one thread
  only "late" or "never" is possible there (see A below).
- Other keys pressed during an opening are still lost if Windows hands them over meanwhile, and done late if it
  keeps them until the opening is finished. Only Stop may act meanwhile.
- No message is shown when the installer, or `Tapalight.exe --quit`, gives the keys back: both do it silently.
  See B.
- No Start-menu entry "Put my keypad's keys back": `Tapalight.exe --quit` already does that when Tapalight is not
  running, and unplugging the keypad does too.

## Global Constraints

- As lightweight as possible: no new dependency, no new process, no new settings, no new file format.
- One source file per AI tool under `src/tools/`. Shared code (`src/core`, `src/app`, `src/actions`, `src/hook`,
  `fuzz/fuzz_parsers.cpp`) names no tool.
- Never change a settings file or a key layout without the user's click. Nothing here does.
- Stop always acts. Dictation never presses Enter. Accept stays guarded as in 0.7.1.
- Documentation never claims more than was tried. README stays as it is; detail goes to `docs/details.md`.
- The printed promises change in the same commit as the code.
- Lines stay under 120 columns. Plain words in comments and in texts shown to the user.
- Every test is written first and seen to fail for the stated reason. No test may depend on a timing margin.
- `src/app/world.cpp`, `src/app/tray.cpp`, `src/app/main.cpp` and `src/app/hid_port.cpp` are in no test program.
- Nothing is installed, pushed, released or tried on the keypad without the owner asking. `tests/e2e.py` opens
  windows: ask before running it.
- Commit messages end with `Co-Authored-By: Claude Opus 5.6 <noreply@anthropic.com>`.

## How to run the tests

- The project's way: `.\build.ps1 -TestsOnly`, then `build\tests.exe`. It has taken 25 to 45 minutes
  while other programs kept it at 100 %.
- The quick way used for 0.7.1: an incremental `mingw32-make -j8 -k -f <makefile kept outside the repository>` with
  the same warnings, `-O0` and no `-flto`, output in the git-ignored `obj\` folder directly under the worktree
  Then `obj\tests.exe`.
- One test: `tests.exe <part of its name>`. Below, `tests.exe` means whichever of the two was built.
- Two timing tests of unchanged code have failed in full runs on the loaded PC and passed alone
  (`Hands_let_go_when_asked_and_when_they_end`, `a_file_held_throughout_is_given_up_after_about_a_second`). Run a
  failing one alone before treating it as real.
- The whole `.\build.ps1` runs once, at the end (Task 6).

## Review Focus

What the unit tests cannot show, most likely first. Each has its place in a task or in the trials.

1. **A real opening may never hand the press over.** `WM_HOTKEY` is posted; it reaches the keys' window during an
   opening only if the shell runs a message loop there. If no real opening does, Task 1 changes nothing you can see.
   Trial 1 settles it, and can be done on 0.7.1 today.
2. **Esc sent from inside the shell's loop.** Whether it reaches the window in front, and whether what is being
   opened still comes to the front afterwards. Trial 1.
3. **The message beside the clock may never be seen.** It is said once; Windows drops it in the first hour of a new
   Windows account, and what it does at sign-in or under Do not disturb is not known. Trials 2 to 8.
4. **A Stop during a Dictate press that is still opening its app.** Esc is sent and the dictation then begins all
   the same, where a Stop at any other time ends it. A test pins it (Task 1), the documentation says it, and item G
   asks whether that is wanted.
5. **The fuzz target on Linux.** It was type-checked with the Windows toolchain only. GitHub's first fuzz run
   shows whether it compiles with a 32-bit `wchar_t`, whether the second target and its dictionary are found, and
   whether a rule (the review reader's "a table at the end changes nothing" first) is false under real fuzzing.
   A rule that proves false is dropped; a reader is never bent to fit a rule. `build.sh` stops at the first error,
   so if `fuzz_codex` does not build there the fuzz job is red and `fuzz_parsers` is not fuzzed either until that is
   mended.

---

### Task 0: File the plan

- [ ] Make the worktree and branch (see Base). File this plan as
  `docs/superpowers/plans/2026-12-25-tapalight-stop-not-lost.md`, with local paths taken out and the remarks about
  the owner's own PC cut (in "What 0.7.2 does not do", item B and "Not verified").

```
git add docs/superpowers/plans/2026-12-25-tapalight-stop-not-lost.md
git commit -m "Plan: 0.7.2, Stop never ignored, a notice for keys left lent, Codex's readers fuzzed" -m "Co-Authored-By: Claude Opus 5.6 <noreply@anthropic.com>"
```

---

### Task 1: Stop acts at once while something is being opened

**Files:**
- Modify: `src/actions/action.h` (struct `Action`), `src/actions/ai.cpp` (the `ai-stop` entry)
- Modify: `src/app/hands.h`, `src/app/hands.cpp`
- Modify: `src/app/version.h` (`TL_PATCH 2`)
- Modify: `docs/details.md`
- Test: `tests/native/action_tests.cpp`, `tests/native/hands_tests.cpp`

**Interfaces:**
- Consumes: `Bindings::pressed(int key, double now, double waited = 0)`, `waitedInQueue()`, `Call`, `Memory`
  (all 0.7.1).
- Produces: `bool Action::atOnce` (last member, default `false`); `void Bindings::pressedMeanwhile(int key, double
  now)`; `void Bindings::tellWhy(const Memory &memory, double now)` (private); `int keyOf(WPARAM hotkey)` in
  `hands.cpp`'s anonymous namespace.

**What the code does today (read at `2287769`):**
- `Hands::State::handle` (`src/app/hands.cpp:181-186`) drops a `WM_HOTKEY` that arrives while `working`; only other
  messages go into `later`.
- The only thing on the keys' thread that can run a message loop is `ShellExecuteExW` in `shellOpen`
  (`src/app/world.cpp:170-179`), reached from `openTarget`, `openLink` and `startApp`, all inside `action.press`.
- Running all of `pressed()` inside itself would strand a held dictation key: the inner `releaseAll()` empties
  `held_`, and `tick` then never finds the release. So only a narrow path may run meanwhile.
- A press that waits in the queue behind a blocking opening is done afterwards by `pressed()`, late. Unchanged.

- [ ] **Step 1: Write the failing test for the flag** in `tests/native/action_tests.cpp`, after
  `Only_dictation_has_something_to_let_go`.

```cpp
TEST(Only_Stop_may_be_done_while_another_action_is_under_way) {
    for (const Action *action : allActions()) {
        CHECK(action->atOnce == (action->id == "ai-stop"));
        if (!action->atOnce) continue;
        CHECK(!action->release && !action->keys && !action->sent);
        for (const Place &place : {at::none, at::claude, at::codex, at::terminal, at::editor}) {
            Rig r;
            r.world.inFront = place;
            action->press(r.call(false, 0));
            for (const std::string &line : r.world.take()) CHECK(line.starts_with("down ") || line.starts_with("up "));
            CHECK(!r.memory.problem && !r.memory.session && !r.memory.dictating.active());
        }
    }
}
```

If `Place`, `at::editor` or a member named here is spelt otherwise in `tests/native/recorder.h` and
`src/actions/action.h`, use the spelling found there and ledger it; the assertions stay.

- [ ] **Step 2: Add the member only, and see the test fail.** In `src/actions/action.h`, as the **last** member of
  `Action` (so every existing designated initialiser still compiles under `-Werror`):

```cpp
    // It may be done while another action is still under way, as while the shell opens something. Its press
    // only looks at what is in front, sends keys and leaves a notice. It has no release, and is not told how
    // long the press waited.
    bool atOnce = false;
```

Run: `tests.exe Only_Stop_may`
Expected: FAIL at the first `CHECK`, for `ai-stop` only.

- [ ] **Step 3: Say it for Stop.** In `src/actions/ai.cpp`, the `ai-stop` entry gets `.atOnce = true` after
  `.common = 2`. No other action.

Run: `tests.exe Only_Stop_may`
Expected: PASS.

- [ ] **Step 4: Write the failing tests for the keys** in `tests/native/hands_tests.cpp`. In the anonymous
  namespace that holds `Pumping`, give `Pumping` a second override and add `Nested` after it:

```cpp
    bool openLink(const std::string &uri) override {
        if (inside) inside();
        return Recorder::openLink(uri);
    }
```

```cpp
// As Rig, but a key can be pressed while something is being opened. The left key opens.
struct Nested {
    ClaudeHearsPrograms with;
    Pumping world;
    Hotkeys hotkeys;
    Bindings bindings{world, hotkeys};
    Nested() {
        world.inFront = at::claude;
        Keys keys = chosen();
        keys.left = {"open", "C:\\x", ""};
        bindings.set(keys, kAll);
    }
};
```

After the namespace closes, before `Hands_put_off_what_arrives_while_something_is_being_opened`:

```cpp
TEST(Bindings_do_Stop_at_once_while_something_is_being_opened) {
    Nested d;
    int depth = 0;
    d.world.inside = [&] {
        if (depth++) return;      // an opening inside the opening must fail the test, not end it
        d.world.lentDown = true;  // pressed since the opening began
        d.bindings.pressedMeanwhile(kRight, 1);
        d.bindings.pressedMeanwhile(kTurnLeft, 1);  // the dial is ignored
        d.bindings.pressedMeanwhile(kLeft, 1);      // and so is another opening
        for (const int key : {kPress, -1, kKeys, 1000}) d.bindings.pressedMeanwhile(key, 1);
    };
    d.bindings.pressed(kLeft, 1);
    CHECK(d.world.take() == Log{"let go", "down Esc", "up Esc", "open C:\\x"});  // not Ctrl+Esc, and before it opened
}

TEST(Bindings_keep_what_the_other_action_says_apart_from_a_Stop_meanwhile) {
    Nested d;
    d.world.inFront = at::none;
    d.world.opens = false;
    d.world.inside = [&] { d.bindings.pressedMeanwhile(kRight, 1); };
    d.bindings.pressed(kLeft, 1);
    CHECK(d.world.take() == Log{"tell Stop works only while an AI app, a terminal, VS Code or Cursor is in front.",
                                "open C:\\x", "tell What you chose to open could not be opened."});
    REQUIRE(d.bindings.problem());
    CHECK(*d.bindings.problem() == "What you chose to open could not be opened.");
    d.bindings.pressed(kRight, 2);  // the same within ten seconds is not said again
    CHECK(d.world.take().empty());
}

TEST(Bindings_still_find_the_release_after_a_Stop_while_dictation_went_to_its_app) {
    Nested d;
    d.world.inFront = at::editor;
    d.world.all = {{"claude", "c", Status::Attention, 1}};
    d.world.inside = [&] { d.bindings.pressedMeanwhile(kRight, 1); };
    d.hotkeys.down.insert(kMiddle);
    d.bindings.pressed(kMiddle, 1);
    CHECK(d.world.take() == Log{"down Esc", "up Esc", "link claude://code/needs-input"});
    CHECK(d.world.held == kMiddle);
    d.world.inFront = at::claude;
    d.bindings.tick(1.1);
    CHECK(d.world.take() == Log{"down RightCtrl"});
    d.hotkeys.down.clear();
    d.bindings.tick(2);
    CHECK(d.world.take() == Log{"up RightCtrl"});  // with all of pressed() run meanwhile it stayed down
    CHECK(!d.bindings.busy());
}
```

After `Hands_put_off_what_arrives_while_something_is_being_opened`:

```cpp
TEST(Hands_do_Stop_at_once_while_something_is_being_opened) {
    const auto world = std::make_shared<Pumping>();
    Bench b;
    b.hands.stop();
    Hands hands(world, [&](HWND) {
        auto made = std::make_unique<Bench::Pretended>();
        made->down = b.down;
        made->grabbed = b.grabbed;
        return made;
    });
    world->inFront = at::claude;
    Keys keys = chosen();
    keys.left = {"open", "C:\\x", ""};
    hands.set(keys, kAll);
    REQUIRE(soon([&] { return *b.grabbed == 5; }));
    world->inside = [&] {  // on the thread of the keys, as the shell's own loop is
        PostMessageW(b.window(), WM_HOTKEY, static_cast<WPARAM>(kRight + kKeys * 2), 0);   // Stop, with Ctrl held
        PostMessageW(b.window(), WM_HOTKEY, static_cast<WPARAM>(kTurnLeft), 0);
        PostMessageW(b.window(), WM_HOTKEY, static_cast<WPARAM>(kKeys * 16 + kRight), 0);  // no key of ours
        MSG message;
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
    };
    b.press(kLeft);  // returns when all of it is done
    CHECK(world->take() == Log{"down Esc", "up Esc", "open C:\\x"});
}
```

The three Bindings tests use no clock. The Hands test waits as every Hands test does, up to 2 s for the keys to be
taken (`soon`) and up to 1 s in `stop()`; once that has happened nothing in it depends on how long anything takes.

- [ ] **Step 5: Declare `pressedMeanwhile` with an empty body and see the tests fail.** In `src/app/hands.h`,
  class `Bindings`, public, after `pressed`:

```cpp
    // A press that comes while pressed() is still doing another action. Done at once if its action may be,
    // apart from what the other action holds and has to say. Any other press is ignored.
    void pressedMeanwhile(int key, double now);
```

In `src/app/hands.cpp`: `void Bindings::pressedMeanwhile(int, double) {}` for this step.

Run: `tests.exe Stop_at_once`, `tests.exe Stop_meanwhile` and `tests.exe still_find`
Expected: `Bindings_do_Stop_at_once…` FAILS with the log `{"open C:\\x"}`;
`Bindings_keep_what_the_other_action_says…` FAILS (no "tell Stop works only…");
`Hands_do_Stop_at_once…` FAILS with `{"open C:\\x"}`.
`Bindings_still_find_the_release…` fails here too (no Esc); its own proof is Step 7.

- [ ] **Step 6: Write the real code** in `src/app/hands.cpp`.

In the anonymous namespace, after `waitedInQueue()`:

```cpp
// The control that a hotkey's identifier is of, or -1 if it is none of ours.
int keyOf(WPARAM hotkey) {
    return hotkey < static_cast<WPARAM>(kKeys * kModifiers) ? static_cast<int>(hotkey % kKeys) : -1;
}
```

`tellWhy` takes the memory to read: declaration `void tellWhy(const Memory &memory, double now);`, its first line
reads `memory.notice ? memory.notice : memory.problem`, and `pressed()` ends with `tellWhy(memory_, now);`.

```cpp
void Bindings::pressedMeanwhile(int key, double now) {
    if (key < 0 || key >= kKeys || !(grabbed_ & 1u << key)) return;
    const Action &action = actionOf(keys_, key);
    if (!action.atOnce) return;
    world_.letGoOfLent();  // one pressed since the other action began: Esc would be Ctrl+Esc
    Memory apart;          // what is held, and what the other action has to say, stay as they are
    action.press({world_, bindingOf(keys_, key), keys_.dictation, key == static_cast<int>(Control::TurnRight), now,
                  apart});
    tellWhy(apart, now);
}
```

In `Hands::State::one`, the `WM_HOTKEY` case becomes one line (`pressed` already ignores a key below 0):
`bindings->pressed(keyOf(wParam), seconds(), waitedInQueue());`

In `Hands::State::handle`, the comment and the `if (working)` block become:

```cpp
    // One thing at a time: the shell may run a message loop of its own while it opens something. A key that is
    // pressed meanwhile is done at once if its action may be and ignored if not, and the rest waits.
    void handle(HWND at, UINT message, WPARAM wParam) {
        if (working) {
            if (message == WM_HOTKEY) {
                if (window) bindings->pressedMeanwhile(keyOf(wParam), seconds());
            } else if (message != WM_TIMER && std::ranges::find(later, message) == later.end()) {
                later.push_back(message);
            }
            return;
        }
```

`later`, `reserve(3)` and everything after stay as they are.

Run: `tests.exe Bindings_` then `tests.exe Hands_`
Expected: all PASS, the existing ones included (`Hands_put_off_what_arrives…` still ignores the dial press sent
from inside; `Hands_know_how_long_a_press_lay_waiting` is unchanged).

- [ ] **Step 7: Prove the two tests that Step 5 could not.** Each change is made, seen to fail, and taken out.
  - Put `releaseAll();` before `world_.letGoOfLent();` in `pressedMeanwhile` (as `pressed()` has it):
    `Bindings_still_find_the_release…` must FAIL at three checks: `CHECK(d.world.held == kMiddle)`,
    `CHECK(d.world.take() == Log{"up RightCtrl"})` and `CHECK(!d.bindings.busy())`.
  - Use `wParam % kKeys` without `keyOf` in `handle`: `Hands_do_Stop_at_once…` must FAIL with a second Esc.
  - Remove `if (!action.atOnce) return;`: `Bindings_do_Stop_at_once…` must FAIL (a wheel line, and
    `open C:\\x` twice) without crashing.
  Ledger each as seen.

- [ ] **Step 8: Version and documentation.**
  - `src/app/version.h`: `TL_PATCH 2`.
  - `docs/details.md`, a new first paragraph under `## Status: early (0.7)`, above the 0.7.1 paragraph:
    > 0.7.2 lets Stop act when its press reaches Tapalight while it is still opening something; such a press was
    > ignored before. This was tried with the tests' pretend opening only.
  - Known limits, replace the bullet that begins "A key pressed while Tapalight is still opening something":
    > - A key pressed while Tapalight is still opening something is done when that is finished, or is lost. Accept
    >   then presses nothing if more than half a second has passed. Stop is treated differently. If Windows hands
    >   Tapalight the press during the opening, Stop acts at once, as at any other time. If Windows keeps the press
    >   until the opening is finished, Stop acts then, late, on whatever is in front by that time, which may be the
    >   window that has just opened.
  - What is unverified, a new list `Keys, new in 0.7.2:` above `Keys, new in 0.7.1:`:
    > - Stop pressed while Tapalight opens something for real. Whether Windows hands the press over during the
    >   opening or only after it is not known for a file, a link or an app, nor where the Esc then lands. Only the
    >   tests' pretend opening was tried.
    > - Whether what is being opened still comes to the front after a Stop pressed meanwhile.
  - Dictation, the sentence "Pressing another key whose action Tapalight does ends any dictation." (it runs over
    two lines) gains a second one:
    > One case differs: a Stop that Windows hands to Tapalight while it is still opening the app to dictate to
    > presses Esc, and the dictation begins all the same.

- [ ] **Step 9: All unit tests, then commit.**

Run: `tests.exe`
Expected: `576 tests run, 0 failed` (571 and five new).

```
git add src/actions/action.h src/actions/ai.cpp src/app/hands.h src/app/hands.cpp src/app/version.h
git add tests/native/action_tests.cpp tests/native/hands_tests.cpp docs/details.md
git commit -m "0.7.2: Stop acts at once while Tapalight is opening something" -m "Co-Authored-By: Claude Opus 5.6 <noreply@anthropic.com>"
```

---

### Task 2: The first look at the keypad finds keys an earlier run left

**Files:**
- Modify: `src/core/keypad_keys.h`, `src/core/keypad_keys.cpp`
- Test: `tests/native/keypad_keys_tests.cpp`

**Interfaces:**
- Consumes: `KeypadKeys::apply`, `neutralKey`, `sends`, the test helpers `KeyPort`, `take`, `kOwn`, `Lender`.
- Produces: `bool KeypadKeys::foundLeft() const`.

**What the code does today:**
- `keys.json` says `"Assigned": true` from before the first write to the keypad (`keypad_keys.cpp:203`) until every
  restore was read back (`:232`). It stays true after a quit with the keypad unplugged, so "the file says Assigned"
  alone would cry wolf.
- A new `KeypadKeys` reads all six controls twice (`:116-125`). A record counts as exactly ours only at `:176`;
  anything else goes into the "someone else's" block (`:176-193`), which ends in `continue`.
- Quit, `--quit`, sleep, sign-out and shutdown give the keys back and leave the file false. A process ended from
  outside, a restore that fails, and any end with the keypad unplugged leave it true.

- [ ] **Step 1: Write the seven tests** at the end of `tests/native/keypad_keys_tests.cpp`.

```cpp
TEST(a_neutral_key_left_by_an_earlier_run_is_found) {
    for (const bool stillWanted : {false, true}) {
        TempDir dir;
        KeyPort port;
        KeypadKeys(dir.path).apply(port, take({kLeft}));  // which ends without giving it back
        KeypadKeys next(dir.path);
        CHECK(!next.foundLeft());  // nothing is known before the keypad is looked at
        next.apply(port, stillWanted ? take({kLeft}) : KeyWishes{});
        CHECK(next.foundLeft());
        next.apply(port, {});
        CHECK(next.foundLeft());  // for as long as this runs
        CHECK(port.keys == kOwn);
    }
}

TEST(what_this_run_lent_itself_is_never_found_left) {
    TempDir dir;
    KeyPort port;
    KeypadKeys keys(dir.path);
    keys.apply(port, take({kLeft, kMiddle}));
    keys.forgetLent();  // as after a keypad that seemed gone and was not
    keys.apply(port, take({kLeft}));
    keys.apply(port, {});
    CHECK(!keys.foundLeft());
}

TEST(keys_that_the_keypad_has_forgotten_are_not_found_left) {
    TempDir dir;
    KeyPort port;
    KeypadKeys(dir.path).apply(port, take({kLeft}));
    port.keys = kOwn;  // unplugged since, or without power
    KeypadKeys next(dir.path);
    REQUIRE(next.owed());
    next.apply(port, take({kLeft}));
    CHECK(!next.foundLeft());
}

TEST(a_shortcut_left_by_an_earlier_run_is_not_found_left) {
    Lender l;
    l.give(kRightCtrl);
    KeypadKeys next(l.dir.path);
    next.apply(l.port, {});
    CHECK(!next.foundLeft());  // it did something meanwhile
    CHECK(l.port.keys == kOwn);
}

TEST(a_neutral_key_of_the_users_own_is_not_found_left) {
    TempDir dir;
    KeyPort port;
    port.keys[kLeft] = neutral(kLeft, kOwn[kLeft]);
    const auto own = port.keys;
    KeypadKeys(dir.path).apply(port, take({kLeft, kMiddle}));
    port.keys = own;  // replugged
    KeypadKeys next(dir.path);
    next.apply(port, take({kLeft, kMiddle}));
    CHECK(!next.foundLeft());
}

TEST(a_look_that_could_not_be_finished_is_not_the_first) {
    TempDir dir;
    KeyPort port;
    KeypadKeys(dir.path).apply(port, take({kLeft}));
    KeypadKeys next(dir.path);
    port.unstable = kPress;
    CHECK_THROWS(next.apply(port, take({kLeft})), PortError);
    CHECK(!next.foundLeft());
    port.unstable = -1;
    next.apply(port, take({kLeft}));
    CHECK(next.foundLeft());
}

TEST(a_key_of_ours_in_a_record_that_someone_changed_is_not_found_left) {
    TempDir dir;
    KeyPort port;
    KeypadKeys(dir.path).apply(port, take({kLeft}));
    port.keys[kLeft][0x18] = 0x01;  // a configurator changed its second layer
    KeypadKeys next(dir.path);
    next.apply(port, take({kLeft}));
    CHECK(!next.foundLeft());  // Tapalight writes nothing there, so it could not say it had put it right
}
```

Use the helpers as the file already has them (`Lender::give`, `kRightCtrl`, `CHECK_THROWS`); if one is spelt
otherwise, use the file's spelling and ledger it.

- [ ] **Step 2: Add `foundLeft()` returning false, and see the first test fail.** In `src/core/keypad_keys.h`,
  public, after `notice()`:

```cpp
    // Whether the first whole look at the keypad found a control sending its neutral key in place of the user's
    // own: an earlier run lent it and did not take it back. Stays so for as long as this runs.
    bool foundLeft() const { return left_; }
```

private: `bool left_ = false;  // what foundLeft() says` (only this one for now: a member that nothing uses yet
stops the build under `-Werror`).

Run: `tests.exe found` and `tests.exe not_the_first`
Expected: `a_neutral_key_left_by_an_earlier_run_is_found` FAILS (five older tests have "found" in their names and
pass), and `a_look_that_could_not_be_finished_is_not_the_first` FAILS at its last check only. The other five new
tests pass and prove nothing yet.

- [ ] **Step 3: The tempting wrong version, to see the other six fail.** In `apply()`, after
  `const bool assigned = saved && saved->assigned;` add `left_ = left_ || assigned;`

Run: `tests.exe found` and `tests.exe not_the_first`
Expected: test 1 PASSES; tests 2 to 7 FAIL. Then take the line out again.

- [ ] **Step 4: The real lines.** In `src/core/keypad_keys.h` the member line becomes
  `bool looked_ = false, left_ = false;  // every control was read once; what foundLeft() says`.
  In `src/core/keypad_keys.cpp`, `apply()`:
  - Directly after the loop that reads every control: `const bool first = !std::exchange(looked_, true);`
  - Directly after the "someone else's" block closes, before `if (wished && (hears || sends(next, …`:

```cpp
        // Exactly as an earlier run left it. Only at the first look: later it is this run's own.
        if (first && current[key] != own && sends(current[key], neutralKey(key))) left_ = true;
```

Run: `tests.exe found`, `tests.exe not_the_first`, then all of `tests.exe`
Expected: all seven PASS, and `583 tests run, 0 failed` (576 and seven).

- [ ] **Step 5: Commit.**

```
git add src/core/keypad_keys.h src/core/keypad_keys.cpp tests/native/keypad_keys_tests.cpp
git commit -m "The first look at the keypad notes keys an earlier run left lent" -m "Co-Authored-By: Claude Opus 5.6 <noreply@anthropic.com>"
```

---

### Task 3: Say once that keys were left lent

**Files:**
- Modify: `src/core/key_keeper.h`, `src/core/key_keeper.cpp`
- Modify: `src/app/engine.h`, `src/app/engine.cpp`
- Modify: `src/app/tray.h`, `src/app/tray.cpp` (in no test program)
- Modify: `docs/details.md`
- Test: `tests/native/key_keeper_tests.cpp`, `tests/native/engine_tests.cpp`

**Interfaces:**
- Consumes: `KeypadKeys::foundLeft()` (Task 2).
- Produces: `const std::optional<std::string> &KeyKeeper::news() const`; `Snapshot::keysNews`;
  `void Tray::say(const std::wstring &text, bool later = false)`.

**The condition (all three):** the first whole look found a control exactly as an earlier run left it; a `keep()`
has since succeeded; and that `keep()` had nothing else to report. **Never shown:** when the keypad had its own keys
back, when only a shortcut or media key was left, when another program changed the record, for this run's own keys,
after a run that gave them back, after `--quit` or the installer, with `--simulate`.

**The text (156 characters; Windows asks for 200 at most beside the clock).** Its last sentence does not say who
put the keys right, so it is also true where a replug did it before Tapalight could:

> Your keypad's keys were still set for Tapalight from an earlier run. Without Tapalight running, such a key does
> nothing by itself. They are right again now.

- [ ] **Step 1: Write the six tests** at the end of `tests/native/key_keeper_tests.cpp`.

```cpp
TEST(KeyKeeper_tells_of_keys_that_an_earlier_run_left_lent) {
    const std::string text = "Your keypad's keys were still set for Tapalight from an earlier run. Without Tapalight "
                             "running, such a key does nothing by itself. They are right again now.";
    CHECK(text.size() <= 200);  // what Windows asks of a message beside the clock
    for (const bool stillWanted : {true, false}) {
        Setup s;
        KeypadKeys(s.dir.path).apply(*s.pad, s.one);  // an earlier run, which never gave the key back
        CHECK(!s.keeper.news());
        CHECK(s.keeper.keep(stillWanted ? s.one : KeyWishes{}));
        CHECK(s.keeper.news() == text);
        CHECK(!s.keeper.problem());
        CHECK(s.keeper.keep({}) && s.keeper.keep(s.one));
        CHECK(s.keeper.news() == text);
    }
}

TEST(KeyKeeper_tells_of_left_keys_only_once_they_are_put_right) {
    Setup s;
    KeypadKeys(s.dir.path).apply(*s.pad, s.one);
    s.pad->refuses = 2;  // the left key is not written, once
    CHECK(!s.keeper.keep({}));
    CHECK(!s.keeper.news());
    CHECK(s.keeper.keep({}));
    CHECK(s.keeper.news().has_value());
}

TEST(KeyKeeper_tells_nothing_of_keys_it_lent_itself) {
    Setup s;
    CHECK(s.keeper.keep(s.one));
    s.absent = s.pad->failOnce = true;  // the keypad seemed gone, and was not
    CHECK(!s.keeper.keep(s.one));
    s.absent = false;
    CHECK(s.keeper.keep(s.one));
    CHECK(s.keeper.keep({}));
    CHECK(!s.keeper.news());
}

TEST(KeyKeeper_tells_nothing_when_the_keypad_had_forgotten_the_keys) {
    Setup s;
    KeypadKeys(s.dir.path).apply(*s.pad, s.one);
    s.pad->keys = SimulatedPort{}.keys;  // unplugged since
    CHECK(s.keeper.keep(s.one));
    CHECK(!s.keeper.news());
}

// As Quit, --quit from the installer, sleep and sign-out end: keep({}) and finish().
TEST(KeyKeeper_tells_nothing_after_a_run_that_gave_the_keys_back) {
    Setup s;
    CHECK(s.keeper.keep(s.one));
    CHECK(s.keeper.keep({}));
    s.keeper.finish();
    KeyKeeper next(s.dir.path, [&]() -> std::unique_ptr<LedPort> { return std::make_unique<Shared>(s.pad); },
                   s.keyboard);
    CHECK(next.keep(s.one));
    CHECK(next.keep({}));  // a second look, with the file saying that keys are lent
    CHECK(!next.news());
}

TEST(KeyKeeper_does_not_say_all_is_right_while_one_key_is_not) {
    Setup s;
    KeyWishes two = s.one;
    two[0] = neutralWish(0);
    KeypadKeys(s.dir.path).apply(*s.pad, two);  // an earlier run left two
    s.pad->keys[0][0x18] = 0x01;  // and a configurator then changed the right key's second layer
    CHECK(s.keeper.keep(s.one));
    CHECK(s.keeper.problem().value_or("").find("right key") != std::string::npos);
    CHECK(!s.keeper.news());
}
```

Use `Setup`'s members as the file has them (`pad`, `one`, `dir`, `keeper`, `keyboard`, `absent`, `Pad::refuses`,
`failOnce`); if one is spelt otherwise, use the file's spelling and ledger it.

- [ ] **Step 2: Add `news()` returning nothing, and see the first test fail.** `src/core/key_keeper.h`, public,
  after `problem()`:

```cpp
    // What to tell the user once: an earlier run left keys lent, and they are now as they should be. Set by the
    // first keep() that succeeds with nothing else to report once such keys were found, and kept.
    const std::optional<std::string> &news() const { return news_; }
```

private: `std::optional<std::string> news_;`

Run: `tests.exe KeyKeeper_tells`
Expected: `…tells_of_keys_that_an_earlier_run_left_lent` FAILS, and
`…tells_of_left_keys_only_once_they_are_put_right` FAILS at its last check only. The other three that run pass
and prove nothing yet (`KeyKeeper_does_not_say_all_is_right_while_one_key_is_not` is not matched; it passes too).

- [ ] **Step 3: The tempting wrong version, to see the guards fail.** For this step only: add `kLeftLent` to
  `key_keeper.cpp`'s anonymous namespace now (as in Step 4); in `key_keeper.h` declare
  `std::optional<std::string> news() const;`; and in `key_keeper.cpp` define

```cpp
std::optional<std::string> KeyKeeper::news() const {
    return keys_.foundLeft() ? std::optional<std::string>(kLeftLent) : std::nullopt;
}
```

Run: `tests.exe KeyKeeper_`
Expected: the first test PASSES; `…only_once_they_are_put_right` and `…while_one_key_is_not` FAIL. Put the
header's `news()` of Step 2 back.

- [ ] **Step 4: The real code** in `src/core/key_keeper.cpp`. In the anonymous namespace:

```cpp
// Under 200 characters, which is what Windows asks of a message beside the clock.
constexpr const char *kLeftLent =
    "Your keypad's keys were still set for Tapalight from an earlier run. Without Tapalight running, such a key "
    "does nothing by itself. They are right again now.";
```

In `keep()`, directly after `problem_ = needed ? keys_.notice() : std::nullopt;`:
`if (!problem_ && !news_ && keys_.foundLeft()) news_ = kLeftLent;`

Run: `tests.exe KeyKeeper_`
Expected: all six new tests PASS and every older one still does.

- [ ] **Step 5: Prove three guards by mutation,** each made, seen and taken out; ledger each.
  - Task 2's wrong line `left_ = left_ || assigned;` put back: `…when_the_keypad_had_forgotten_the_keys` and
    `…after_a_run_that_gave_the_keys_back` must FAIL.
  - `first &&` replaced by `(first || true) &&` in `keypad_keys.cpp` (taken out whole, `first` would be unused and
    stop the build): `…of_keys_it_lent_itself` must FAIL.
  - `!problem_ &&` removed in `keep()`: `…while_one_key_is_not` must FAIL.

- [ ] **Step 6: The engine passes it on.** First the two checks, in `tests/native/engine_tests.cpp`:
  - in `engine_gives_back_the_keys_of_one_that_was_killed`, after `CHECK(e->stop());`:
    `CHECK(e->snapshot().keysNews.has_value());`
  - in `engine_lends_keys_for_the_chosen_actions_and_gives_them_back`, after `CHECK(e->stop());`:
    `CHECK(!e->snapshot().keysNews);`

  `src/app/engine.h`, in `Snapshot`, after `keysProblem`:
  `std::optional<std::string> keysNews;  // to tell once, as KeyKeeper::news()`

  Run: `tests.exe engine_gives_back` — Expected: FAIL at the new check (the member is never set).

  `src/app/engine.cpp`, in `publish()`, after `published.keysProblem = keeper.problem();`:
  `published.keysNews = keeper.news();`

  Run: `tests.exe engine_` — Expected: PASS, both.

  The second check has passed all along, so see it fail once: put Task 2's wrong line
  `left_ = left_ || assigned;` back. `engine_lends_keys_for_the_chosen_actions_and_gives_them_back` must FAIL at
  `CHECK(!e->snapshot().keysNews)` (its second look finds the file saying Assigned). Take it out; ledger it.

- [ ] **Step 7: The tray says it once** (`src/app/tray.cpp` is in no test program; this step is checked by
  compiling and by Trials 2 to 8).
  - `src/app/tray.h`: `void say(const std::wstring &text, bool later = false);` with the comment gaining "With
    later it may wait its turn behind another message; otherwise it is shown now or never." New member
    `bool toldNews_ = false;`
  - `src/app/tray.cpp` (add `#include <utility>`), in `say()`:
    `info.uFlags = NIF_INFO | NIF_SHOWTIP | (later ? 0 : NIF_REALTIME);  // now or never, unless it may wait`
  - In `refresh()`, after `if (!window_.handle()) model_.readLinks(kLinksClosed);` and before the colour is
    compared:

```cpp
    // Once, and only when there is an icon to say it from.
    if (snapshot.keysNews && added_ && !std::exchange(toldNews_, true)) say(shown_text(*snapshot.keysNews), true);
```

  `NIIF_RESPECT_QUIET_TIME` stays, as Microsoft asks.

  Run: `g++ -std=c++20 -municode -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0A00 -Wall -Wextra -Werror -Isrc
  -fsyntax-only src\app\tray.cpp src\app\main.cpp` (one line; take the defines from `build.ps1` if they differ)
  Expected: no output.

- [ ] **Step 8: Documentation,** `docs/details.md` only.
  - Status, add to the 0.7.2 paragraph:
    > When it starts and finds keys of the keypad still set for it from an earlier run, it says so once, in a short
    > Windows message. Only the finding has been tried, with a pretend keypad: the message has not been seen.
  - How the keys work, add to the paragraph that ends "(seen for the left key)":
    > If Tapalight ends without doing that, as when it crashes or is ended from outside, the keypad may be left with
    > the lent keys until it is unplugged or Tapalight runs again, and a key that sends F19 to F24 does nothing by
    > itself meanwhile. When Tapalight next starts and finds such a key, it asks Windows to say so once, as soon as
    > the keys are right again.
  - Known limits, replace the first sentence of the bullet "If Tapalight crashes while the keypad has a lent key"
    (its second sentence, about versions before 0.3.2, stays):
    > - If Tapalight crashes or is ended from outside while the keypad has a lent key, the keypad's keys may do
    >   nothing until you start Tapalight again or replug the keypad. When it starts and finds them so, a short
    >   Windows message says so once, if Windows shows it. Nothing is said if only a shortcut or media key was left,
    >   if the keypad had its own keys back by then, if `--quit` or the installer gave the keys back first, or for as
    >   long as Tapalight has something else to report about the keys.
  - What is unverified, in `Keys, new in 0.7.2:`:
    > - The message about keys left lent: all of it on a real keypad, and the message itself anywhere. The tests
    >   see only that the app knows of such keys. Not known: whether Windows shows it when Tapalight starts with
    >   Windows, during Do not disturb, in the first hour of a new Windows account or after a Windows upgrade, or
    >   behind another message; and whether the keypad still has lent keys after the PC was restarted or switched
    >   off.

- [ ] **Step 9: All unit tests, then commit.**

Run: `tests.exe` — Expected: `589 tests run, 0 failed` (576, seven from Task 2 and six here).

```
git add src/core/key_keeper.h src/core/key_keeper.cpp src/app/engine.h src/app/engine.cpp src/app/tray.h
git add src/app/tray.cpp tests/native/key_keeper_tests.cpp tests/native/engine_tests.cpp docs/details.md
git commit -m "Tapalight says once when it finds keys left lent by an earlier run" -m "Co-Authored-By: Claude Opus 5.6 <noreply@anthropic.com>"
```

---

### Task 4: Rules for Codex's two readers, asked by the unit tests

**Files:**
- Create: `src/tools/codex_rules.h`
- Create: `tests/native/codex_rules_tests.cpp` (`build.ps1` compiles every `tests\native\*.cpp`; no build change)
- Modify (comments only): `src/tools/codex_trust.h`, `src/tools/codex_review.h`, `src/core/settings.h`

**Interfaces:**
- Consumes: `tl::codex::trusts(std::string_view, std::wstring_view, std::span<const HookPlace>)`,
  `tl::codex::reviewsItself(std::string_view)`, `tl::wide`.
- Produces: `const char *tl::codex::brokenRule(std::string_view input, TrustReader = trusts, ReviewReader =
  reviewsItself)`; the aliases `TrustReader` and `ReviewReader`.

**Why a header that takes the readers as arguments:** the fuzzer runs only on GitHub. With the readers passed in,
the same rules are asked on Windows of the real readers and of readers made wrong on purpose, so every rule is seen
to catch something before GitHub ever runs it.

**Rules, and why each is true of the code** (`src/tools/codex_trust.cpp`, `src/tools/codex_review.cpp`):

| Rule | Why |
|---|---|
| No hooks, no trust | `codex_trust.cpp:84`. |
| No `trusted_hash` in the text, no trust | `:90` and `:109-110`. |
| What Codex would write is trusted | Each `[` closes the table before it; the key reads back as `path:event:g:h`. |
| All the hooks exactly when each | `:116-120` is a for-all over a set that does not depend on the hooks asked. |
| A line end or `[x]` at the end changes nothing | It only does the close that the end of the text does anyway. |
| The same hooks, turned off, written after change nothing | The same, and `:90` puts in nothing that is off. |
| Review says yes only where the words are | `codex_review.cpp:100-101`. |
| Review: a line end or `[x]` at the end changes nothing | Walked by hand, and no counterexample in 400 000 tries on a model. If the fuzzer disproves it, the rule goes. |

Rejected as false: "a line end in front changes nothing" (the byte order mark) and "any table at the end changes
nothing" (`[profile]`).

- [ ] **Step 1: Write the test file** `tests/native/codex_rules_tests.cpp`.

```cpp
// The rules that fuzz/fuzz_codex.cpp asks of Codex's readers, asked here of a few inputs and of readers that are
// wrong: the fuzzer runs only on GitHub.
#include <span>
#include <string>
#include <string_view>

#include "check.h"
#include "tools/codex_rules.h"

using namespace tl;

namespace {

const std::string kPath = "C:\\Users\\someone\\.codex\\hooks.json";
const char kDouble = 4;  // the keys in double quotes
const std::string kStop = "[hooks.state.'" + kPath + ":stop:0:0']\ntrusted_hash = \"sha256:ab12\"";

// An input as the fuzzer gives it. A hook's byte of 2 is Stop, group 0, hook 0; 0 is SessionStart.
std::string input(std::string_view path, std::string_view toml, char hooks = 1, char first = 2, char second = 0,
                  char third = 0) {
    return std::string{hooks, first, second, third} + std::string(path) + "\n" + std::string(toml);
}

std::string_view rule(const char *broken) { return broken ? broken : ""; }

}  // namespace

TEST(codexs_readers_keep_the_fuzzers_rules_for_a_few_inputs) {
    const std::string inputs[] = {
        "",
        input("", ""),
        input(kPath, "", 0),
        input(kPath, kStop + "\n"),
        input(kPath, kStop + "\nenabled = false"),
        input(kPath, kStop, 2, 2, 0),
        input(kPath, "model = \"x\""),  // a setting that ends with the text
        input(kPath, "approvals_reviewer = \"auto_review\"\nx = [", 3, 0, 0x15, 0x2A),
        input(kPath, "x = \"\"\"\n" + kStop, 2 | kDouble, 1, 3),
        input("C:\\it's\\hooks.json", kStop, 1 | kDouble),
        input("C:\\it's\\hooks.json", kStop),  // cannot stand between single quotes
        input("\xFF\\hooks.json", "[hooks.state.'\xFF:stop:0:0']\ntrusted_hash = 'x'"),  // not UTF-8
        input("\\\\?\\UNC\\server\\share\\hooks.json", "profile = \"work\"\r\n", 1 | kDouble),
        input("C:\\a\"b\\hooks.json", "[hooks.state.\"C:\\", 1 | kDouble),
    };
    for (const std::string &in : inputs) {
        const std::string_view broken = rule(codex::brokenRule(in));
        if (!broken.empty()) std::printf("     the rule broken: %s\n", std::string(broken).c_str());
        CHECK(broken == "");
    }
}

TEST(a_reader_that_trusts_where_there_are_no_hooks_is_caught) {
    const auto always = [](std::string_view, std::wstring_view, std::span<const HookPlace>) { return true; };
    CHECK(rule(codex::brokenRule(input(kPath, ""), always)) == "trusts hooks when there are none");
}

TEST(a_reader_that_trusts_without_a_hash_is_caught) {
    const auto asked = [](std::string_view, std::wstring_view, std::span<const HookPlace> hooks) {
        return !hooks.empty();
    };
    CHECK(rule(codex::brokenRule(input(kPath, ""), asked)) == "trusts hooks where no trusted hash is written");
}

TEST(a_reader_that_never_trusts_is_caught) {
    const auto never = [](std::string_view, std::wstring_view, std::span<const HookPlace>) { return false; };
    CHECK(rule(codex::brokenRule(input(kPath, ""), never)) == "does not trust what Codex would write");
    CHECK(rule(codex::brokenRule(input(kPath, "", 1 | kDouble), never)) == "does not trust what Codex would write");
    // Nothing is asked where the key could not be written, or of no hooks.
    CHECK(rule(codex::brokenRule(input("C:\\it's\\hooks.json", ""), never)) == "");
    CHECK(rule(codex::brokenRule(input("\xFF", "", 1 | kDouble), never)) == "");
    CHECK(rule(codex::brokenRule(input(kPath, "", 0), never)) == "");
}

TEST(a_reader_that_overlooks_a_hook_turned_off_is_caught) {
    const auto blind = [](std::string_view toml, std::wstring_view file, std::span<const HookPlace> hooks) {
        std::string on(toml);
        for (size_t at; (at = on.find("enabled")) != std::string::npos;) on.replace(at, 7, "ignored");
        return codex::trusts(on, file, hooks);
    };
    CHECK(rule(codex::brokenRule(input(kPath, ""), blind)) ==
          "trusts otherwise once the same hooks, turned off, are written after");
}

TEST(a_reader_that_asks_about_the_first_hook_only_is_caught) {
    const auto first = [](std::string_view toml, std::wstring_view file, std::span<const HookPlace> hooks) {
        return codex::trusts(toml, file, hooks.first(hooks.empty() ? 0 : 1));
    };
    CHECK(rule(codex::brokenRule(input(kPath, kStop + "\n", 2, 2, 0), first)) ==
          "trusts all the hooks but not each, or each but not all");
}

TEST(a_reader_of_trust_that_needs_a_line_end_is_caught) {
    const auto lined = [](std::string_view toml, std::wstring_view file, std::span<const HookPlace> hooks) {
        return toml.ends_with('\n') && codex::trusts(toml, file, hooks);
    };
    CHECK(rule(codex::brokenRule(input(kPath, kStop), lined)) ==
          "trusts otherwise after a line end or another table at the end");
}

TEST(a_reader_that_says_codex_reviews_unasked_is_caught) {
    const auto always = [](std::string_view) { return true; };
    CHECK(rule(codex::brokenRule(input(kPath, "model = \"x\"\n"), codex::trusts, always)) ==
          "says Codex reviews its own requests where the settings do not");
}

TEST(a_reader_of_who_reviews_that_needs_a_line_end_is_caught) {
    const auto lined = [](std::string_view toml) { return toml.ends_with('\n') && codex::reviewsItself(toml); };
    CHECK(rule(codex::brokenRule(input(kPath, "approvals_reviewer = \"auto_review\""), codex::trusts, lined)) ==
          "says otherwise who reviews after a line end or another table at the end");
}
```

- [ ] **Step 2: Write the header with a body that finds nothing, and see eight tests fail.** Create
  `src/tools/codex_rules.h` as in Step 3 but with the body of `brokenRule` being only `return nullptr;` (name the
  unused parameters away so `-Werror` passes).

Run: `tests.exe is_caught`
Expected: all eight `…_is_caught` tests FAIL at their first check (`a_reader_that_never_trusts_is_caught` at its
first two). `codexs_readers_keep_the_fuzzers_rules_for_a_few_inputs` passes and proves nothing yet.

- [ ] **Step 3: The real header** `src/tools/codex_rules.h`.

```cpp
// What is asked of Codex's two readers of config.toml for every input: by the fuzz target on GitHub, and by the unit
// tests on Windows, of the real readers and of wrong ones. No part of the app. It reaches no Windows header: this is
// built on Linux too.
#pragma once
#include <algorithm>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "core/text.h"
#include "tools/codex_review.h"
#include "tools/codex_trust.h"

namespace tl::codex {

using TrustReader = bool (*)(std::string_view, std::wstring_view, std::span<const HookPlace>);
using ReviewReader = bool (*)(std::string_view);

// The rule that a reader breaks on this input, or nullptr. The input is a byte that says how many hooks are asked
// about (its two lowest bits) and whether their keys are written in double quotes (the next bit), a byte for each
// of three hooks (two bits each for the event, the group and the place in it), the path of the hooks file up to
// the first line end, and after that the text of a config.toml.
inline const char *brokenRule(std::string_view input, TrustReader trustReader = trusts,
                              ReviewReader reviewReader = reviewsItself) {
    static constexpr std::string_view kEvents[][2] = {{"SessionStart", "session_start"},
                                                      {"PreToolUse", "pre_tool_use"},
                                                      {"Stop", "stop"},
                                                      {"UserPromptSubmit", "user_prompt_submit"}};
    if (input.size() < 4) return nullptr;
    const bool doubled = (input[0] & 4) != 0;
    const size_t lineEnd = input.find('\n', 4);
    const std::string_view path = input.substr(4, lineEnd == input.npos ? input.npos : lineEnd - 4);
    // The end of the input as it is, not a copy of it: the fuzzer gives a block of exactly that size, so that a
    // reader which looks past the end of the text is caught.
    const std::string_view text = lineEnd == input.npos ? input.substr(input.size()) : input.substr(lineEnd + 1);
    const std::string copy(text);

    // What Codex would write on trusting each hook, and the same with each hook turned off.
    std::vector<HookPlace> hooks;
    std::string written, off;
    for (size_t i = 1; i <= static_cast<size_t>(input[0] & 3); i++) {
        const unsigned b = static_cast<unsigned char>(input[i]);
        const size_t group = (b >> 2) & 3, hook = (b >> 4) & 3;
        hooks.push_back({std::string(kEvents[b & 3][0]), group, hook});
        std::string key(path);
        key.append(":").append(kEvents[b & 3][1]);
        key += ":" + std::to_string(group) + ":" + std::to_string(hook);
        std::string table = doubled ? "[hooks.state.\"" : "[hooks.state.'";
        for (const char c : key) {
            if (doubled && (c == '\\' || c == '"')) table += '\\';
            table += c;
        }
        table += doubled ? "\"]\n" : "']\n";
        table += "trusted_hash = \"sha256:ab12\"\n";
        written += table;
        off += table + "enabled = false\n";
    }
    // Whether the path is one that could be written that way at all.
    bool writable = doubled || path.find('\'') == path.npos;
    std::wstring file;
    try {
        file = wide(path);
    } catch (const std::invalid_argument &) {
        writable = false;  // not UTF-8
    }

    if (trustReader(text, file, {})) return "trusts hooks when there are none";
    const bool trusted = trustReader(text, file, hooks);
    if (trusted && text.find("trusted_hash") == text.npos) return "trusts hooks where no trusted hash is written";
    if (!hooks.empty()) {
        const bool seen = trustReader(copy + "\n" + written, file, hooks);  // asked of a path that is not UTF-8 too
        if (writable && !seen) return "does not trust what Codex would write";
        const bool each = std::all_of(hooks.begin(), hooks.end(), [&](const HookPlace &one) {
            return trustReader(text, file, std::span<const HookPlace>(&one, 1));
        });
        if (each != trusted) return "trusts all the hooks but not each, or each but not all";
    }
    if (trustReader(copy + "\n", file, hooks) != trusted || trustReader(copy + "\n[x]\n", file, hooks) != trusted)
        return "trusts otherwise after a line end or another table at the end";
    if (trustReader(copy + "\n" + off, file, hooks) != trusted)
        return "trusts otherwise once the same hooks, turned off, are written after";

    // Also with the setting put first, so that what follows a plain yes is tried.
    const std::string first = "approvals_reviewer = \"auto_review\"\n" + copy;
    for (const std::string_view toml : {text, std::string_view(first)}) {
        const bool itself = reviewReader(toml);
        if (itself && (toml.find("approvals_reviewer") == toml.npos ||
                       (toml.find("auto_review") == toml.npos && toml.find("guardian_subagent") == toml.npos)))
            return "says Codex reviews its own requests where the settings do not";
        const std::string same(toml);
        if (reviewReader(same + "\n") != itself || reviewReader(same + "\n[x]\n") != itself)
            return "says otherwise who reviews after a line end or another table at the end";
    }
    return nullptr;
}

}  // namespace tl::codex
```

If `HookPlace`'s members, or the name or failure of `tl::wide`, are otherwise in `src/core/settings.h` and
`src/core/text.h`, follow those files and ledger it.

Run: `tests.exe is_caught` then `tests.exe fuzzers_rules`
Expected: all nine PASS.

- [ ] **Step 3a: If a listed input breaks a rule with the real readers,** stop and find out which is wrong, with
  superpowers:systematic-debugging. A reader that is wrong is fixed with a test of its own in
  `tests/native/trust_tests.cpp` or `tests/native/codex_tests.cpp`. A rule that is wrong is dropped, with its
  `…_is_caught` test. Ledger which. Never bend a reader to fit a rule.

- [ ] **Step 4: Prove the nine tests against the real readers,** each change made, seen and taken out; ledger the
  rule text each one reports (these were seen on a model only, not in C++):
  - delete `if (hooks.empty()) return false;` (`codex_trust.cpp:84`): "trusts hooks when there are none";
  - make the `enabled` line set `off = false;` (`:112`): "…once the same hooks, turned off, are written after";
  - drop the `++at` at `:72`: "does not trust what Codex would write" (the inputs with `kDouble`);
  - make `codex_review.cpp:52` `return std::nullopt;`: "says otherwise who reviews…" (the `model = "x"` input).
  And one rule line deleted from `brokenRule` makes its own `…_is_caught` test fail; try two of them.

- [ ] **Step 5: Comments in the three headers the Linux build now reaches.**
  - `src/tools/codex_trust.h` and `src/tools/codex_review.h`, first comment: add "Built on Linux too, for the
    fuzzer: it must reach no Windows header."
  - `src/core/settings.h`, first comment: add "A fuzz target built on Linux includes this header: it must reach no
    Windows header."
  - `src/tools/codex_review.h`, the sentence "Only the lines before the first table are looked at." becomes:
    "Settings are read only from the lines before the first table; a table named approval_policy or profile,
    wherever it stands, still makes the answer no."

- [ ] **Step 6: All unit tests, then commit.**

Run: `tests.exe` — Expected: `598 tests run, 0 failed` (589 and nine).

```
git add src/tools/codex_rules.h src/tools/codex_trust.h src/tools/codex_review.h src/core/settings.h
git add tests/native/codex_rules_tests.cpp
git commit -m "Rules for Codex's two readers of config.toml, asked of right and wrong readers" -m "Co-Authored-By: Claude Opus 5.6 <noreply@anthropic.com>"
```

---

### Task 5: A fuzz target of Codex's own, and documents that name what is fuzzed

**Files:**
- Create: `fuzz/fuzz_codex.cpp`, `fuzz/fuzz_codex.dict`
- Modify: `.clusterfuzzlite/build.sh`, `.clusterfuzzlite/Dockerfile` (comment), `.github/workflows/fuzz.yml`
- Modify: `fuzz/fuzz_parsers.cpp`, `src/hook/message.h`, `src/tools/hook_tool.h` (comments), `SECURITY.md`,
  `docs/details.md`

**Interfaces:**
- Consumes: `tl::codex::brokenRule` (Task 4); `fuzz/text_portable.cpp`, which stands in for `src/core/text.cpp`.
- Produces: the fuzz target `fuzz_codex` and its dictionary in `$OUT`.

- [ ] **Step 1: The harness** `fuzz/fuzz_codex.cpp`.

```cpp
// libFuzzer target for Codex's config.toml, which Tapalight only reads: whether its hooks are trusted there, and
// who answers its requests for permission. Besides crashes it looks for an answer that tools/codex_rules.h rules out.
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>

#include "tools/codex_rules.h"

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    if (const char *rule = tl::codex::brokenRule({reinterpret_cast<const char *>(data), size})) {
        std::fprintf(stderr, "Codex's reader %s\n", rule);
        std::abort();
    }
    return 0;
}
```

Run: `g++ -std=c++20 -Isrc -Wall -Wextra -fsyntax-only fuzz/fuzz_codex.cpp`
Expected: no output, exit 0.

- [ ] **Step 2: The dictionary** `fuzz/fuzz_codex.dict`, one entry a line, in libFuzzer's form:

```
"[hooks.state."
"trusted_hash"
"enabled"
"false"
"sha256:"
":stop:0:0"
"\\\\?\\"
"\\\\?\\UNC\\"
"approvals_reviewer"
"approval_policy"
"auto_review"
"guardian_subagent"
"on-request"
"on-failure"
"profile"
"\"\"\""
"'''"
"\xEF\xBB\xBF"
```

- [ ] **Step 3: The build.** `.clusterfuzzlite/build.sh`: its second line becomes
  `# Builds the libFuzzer targets. $CXX, $CXXFLAGS, $LIB_FUZZING_ENGINE and $OUT come from` (the sentence that
  runs on into the third line stays), and this is appended:

```bash
# A tool's own readers have a target of their own, and words for the fuzzer to try.
$CXX $CXXFLAGS -std=c++20 -Isrc $LIB_FUZZING_ENGINE fuzz/fuzz_codex.cpp fuzz/text_portable.cpp \
    src/tools/codex_trust.cpp src/tools/codex_review.cpp -o "$OUT/fuzz_codex"
cp fuzz/fuzz_codex.dict "$OUT/"
```

`.clusterfuzzlite/Dockerfile`, first line: "for the fuzz targets (fuzz/)".

- [ ] **Step 4: The workflow.** `.github/workflows/fuzz.yml`, the comment at its top becomes:

```
# Fuzzes these readers of what comes from outside Tapalight: JSON, what an AI tool hands the hook, the hook's
# messages, the keypad's replies and Codex's config.toml (harnesses in fuzz/), with ClusterFuzzLite under
# AddressSanitizer and UndefinedBehaviorSanitizer. fuzz-seconds is for all the targets together.
# Pull requests fuzz the change; pushes to main and the weekly run fuzz for longer.
```

and `fuzz-seconds` becomes `${{ github.event_name == 'pull_request' && 240 || 1200 }}`, so that the first target
keeps the time it has today (see C under "Waiting for your answer": to keep 120 and 600, leave this line alone).

- [ ] **Step 5: Try the new function on Windows with a random driver,** kept outside the repository as for 0.7.1:
  link `fuzz/fuzz_codex.cpp`, `fuzz/text_portable.cpp`, `src/tools/codex_trust.cpp`, `src/tools/codex_review.cpp`
  and a small driver that feeds `LLVMFuzzerTestOneInput` changed copies of the inputs of Task 4's first test.
  Expected: no abort over at least a million inputs. Then make one reader wrong (delete `codex_trust.cpp:84`) and
  see the driver abort, and restore it. Note the real count for Step 7. If an input aborts with the real readers,
  go to Task 4 Step 3a with that input.

- [ ] **Step 6: Comments that spoke of one target.** `fuzz/fuzz_parsers.cpp`, the last sentence of its first
  comment becomes: "A tool's own settings that are not JSON are read by that tool's own files, and fuzzed by a
  target of that tool's own beside this one." In `src/hook/message.h` and `src/tools/hook_tool.h`, second line,
  "the fuzz target" becomes "the shared fuzz target (fuzz/fuzz_parsers.cpp)".

- [ ] **Step 7: The documents.**
  - `SECURITY.md`, the bullet that begins "What Tapalight reads from outside itself" becomes:

```
- These readers of what comes from outside Tapalight are fuzzed with ClusterFuzzLite under AddressSanitizer and
  UndefinedBehaviorSanitizer: the JSON reader that reads every JSON settings file before anything in it is used or
  changed, the hook's reader of what an AI tool hands it, the app's reader of the hook's messages, the reader of
  the keypad's replies, and the two readers of Codex's `config.toml`. The making of the packet that writes a key is
  fuzzed with them. Nothing else is: not the search of a tool's settings file for the hook's name before the tool
  is disconnected, not what Tapalight makes of a settings file once it has been read as JSON, of a shortcut you
  typed or of the events over time, nor what it takes from Windows and from its own pipe.
```

  - `docs/details.md`, "Checks on GitHub" (rewrapped under 120 columns; the link was wrong from `docs/`):

```
Every change is built and tested there: the unit tests, the real app with a pretend keypad, a CodeQL security scan,
fuzzing of the readers that SECURITY.md names, and an OpenSSF Scorecard. A tag `v*` builds the installer there and
drafts a release with its checksum and signed build provenance. [SECURITY.md](../SECURITY.md) has the details.
```

  - Status, replace the whole 0.7.2 paragraph (the sentences of Tasks 1 and 3 about what was tried go; the last
    sentence below stands for them) with:
    > 0.7.2 lets Stop act when its press reaches Tapalight while it is still opening something; such a press was
    > ignored before. When it starts and finds keys of the keypad still set for it from an earlier run, it says so
    > once, in a short Windows message. The two readers of Codex's `config.toml` have a fuzz target of their own,
    > which GitHub has not built or run yet. None of it has been tried on a real keypad: Stop was tried with the
    > tests' pretend opening only, and the message has not been seen.
  - What is unverified, after the 0.7.1 bullet about the fuzzing of what an AI tool hands the hook:
    > - New in 0.7.2: the fuzz target for Codex's `config.toml` readers was written on Windows, where the compiler
    >   used for Tapalight refuses `-fsanitize=fuzzer`, so no fuzzer has run it. Its rules were tried there by the
    >   unit tests, on a few inputs and on readers made wrong on purpose, and by a small random driver over N
    >   inputs. GitHub's fuzzer has not built or run it yet. There it runs with a stand-in for Windows' reading of
    >   UTF-8.

    with the real N of Step 5 (leave the driver clause out if Step 5 was not done).
  - "Adding an AI tool", after the paragraph that ends "(see `tool.h`)":
    > A tool that reads a file of its own that is not JSON gives those readers rules and a fuzz target of their own,
    > as `src/tools/codex_rules.h` and `fuzz/fuzz_codex.cpp` are, and a line in `.clusterfuzzlite/build.sh`.

    and in the same section "Everything about a tool is in its own files in `src/tools`" gains ", but for its fuzz
    target, if it has one" before whatever follows it.

- [ ] **Step 8: Check and commit.**

Run: `tests.exe` — Expected: `598 tests run, 0 failed`.
Run: `g++ -std=c++20 -Isrc -Wall -Wextra -fsyntax-only fuzz/fuzz_parsers.cpp` — Expected: no output.
Run: a search of the lines this task added for any longer than 119 columns — Expected: none.

```
git add fuzz/fuzz_codex.cpp fuzz/fuzz_codex.dict fuzz/fuzz_parsers.cpp .clusterfuzzlite .github/workflows/fuzz.yml
git add src/hook/message.h src/tools/hook_tool.h SECURITY.md docs/details.md
git commit -m "Fuzz Codex's two readers of config.toml, and name the readers that are fuzzed" -m "Co-Authored-By: Claude Opus 5.6 <noreply@anthropic.com>"
```

---

### Task 6: The whole build, and what waits for the owner

- [ ] **Step 1:** `.\build.ps1` on the last commit. Expected: `598 tests run, 0 failed`, both size limits met, an
  installer in `dist\` that is **not** run. Then the widths of everything added:
  `git diff 2287769 -U0 -- src tests fuzz .clusterfuzzlite .github SECURITY.md docs/details.md | Select-String
  '^\+[^+]' | Where-Object { $_.Line.Length -gt 120 }` (one line; the leading + counts as one). Expected: nothing.
- [ ] **Step 2:** Ask the owner before `python -X utf8 -I tests/e2e.py build\Tapalight.exe` (it opens windows for
  some minutes). By reading it needs no change. A picture group that fails on the PC in use is run again alone.
- [ ] **Step 3:** One fresh review of the whole branch, one fix pass, as superpowers:executing-plans says.
- [ ] **Step 4:** Report with the rulings, the deferred minors and the trials below. Install, push and release only
  when the owner asks.
- [ ] **Step 5 (after the owner has pushed and GitHub's fuzz job is green):** in `docs/details.md` take out "which
  GitHub has not built or run yet", and shorten the 0.7.2 and 0.7.1 fuzz bullets to what that run showed. The log
  must name both `fuzz_parsers` and `fuzz_codex`, and show `-dict=` for the second. If the fuzz job is red, or a
  rule had to be dropped, mend that first: until the job is green `SECURITY.md` says more than is so.

---

## Trials for the owner (they need a keypad; 2 to 8 need 0.7.2 installed)

1. **Does Windows ever hand a press over during an opening?** This can be done on 0.7.1 today. Give the dial's
   press "Open" with a program file downloaded from the web. In a terminal, type a few letters at the prompt and do
   not press Enter: Esc clears them, which is how an Esc is seen. Press the dial; with Windows' question up, click
   the terminal and press Stop once. Wait ten seconds, then close the question with Cancel, not Run (a late Esc goes
   to whatever is in front, which after Run is the program that opened). After Cancel, Tapalight says "What you
   chose to open could not be opened."; that is expected.
   - No question comes up (Tapalight asks Windows to show nothing of its own): this file settles nothing. Say so;
     another kind of opening is needed.
   - The letters go at once, with the question still up, on 0.7.1: the opening had already returned to Tapalight.
     That settles nothing either.
   - The letters go only after the question is closed, or Tapalight then says "Stop works only while…": the press
     waited in the queue. 0.7.2 changes nothing there.
   - Neither, ever: the press was handed over and dropped. That is the case 0.7.2 mends: on 0.7.2 the letters
     should go while the question is still up.
2. With a layout on and the settings window closed, end `Tapalight.exe` by force (Task Manager, Details tab, End
   task; or `taskkill /F /IM Tapalight.exe`). Press the left or the right key: nothing should happen. If the key
   still does its own function, Tapalight was closed in an orderly way and gave the keys back: end it by force.
3. Start Tapalight from the Start menu: the message once, and the keys work.
4. Quit from the tray and start again: no message.
5. End it again, replug the keypad and start: no message.
6. End it again and run the installer: no message.
7. End it again, sign out and in with "Start with Windows" on: message or not, note which.
8. End it again and start with Do not disturb on: note what happens.

## Waiting for your answer

Each has a default that the plan builds unless you say otherwise.

**A. A Stop that Windows keeps in the queue.** Two of your rules meet here: "Stop always acts" (0.7.1 presses Esc
however late) and the review's "at the press, never later". On the keys' one thread only late or never is possible
for such a press. *Default: late, as now, and the documentation says so.* The only way to "at the press" is to open
things on a helper thread: about 35 lines in `world.cpp` that no unit test runs. Not in this plan.

**B. The installer and `--quit` say nothing.** A note left by
`--quit` for the next start cannot work on the upgrade that introduces it, because the installer runs the old
program's `--quit`. *Default: nothing is said there, and the documentation says so.*

**C. May a file in `fuzz/` be named for a tool, and how long to fuzz?** `fuzz/fuzz_codex.cpp` and its dictionary
name Codex; the shared target still names no tool. *Default: yes, a tool's own target is that tool's file.* If no:
one target, with a list of rule functions in `src/tools` that `fuzz_parsers.cpp` loops over, no dictionary, and the
same bytes for JSON and TOML. The fuzz time is for all targets together. *Default: 240 and 1200 seconds, so the
first target keeps its time; each of the two fuzz jobs then takes about two minutes longer on a pull request, and
about ten minutes longer on a push to main and in the weekly run.*

**D. The wording of the message, and which keys it covers.** As planned it speaks only of keys that did nothing
(F19 to F24). A run that left only a shortcut or media key gets no message; covering it means dropping the middle
sentence. *Default: as planned.*

**E. CodeQL's five notes "loop counter changed in the body".** GitHub shows them at `src/tools/codex_trust.cpp:72`
(pull request 10), `src/tools/codex_review.cpp:19`, `:23` and `:24`, and `src/core/settings.cpp:384` (main). All
are correct code that steps over what it has just read: an escape (`codex_trust.cpp:72`, `codex_review.cpp:19`),
the closing quotes of a string of several lines (`:23`, `:24`), and the second half of a surrogate pair
(`settings.cpp:384`). *Default: not in 0.7.2.* If wanted: all five rewritten as `while` loops in one commit of
their own, each with a test that pins what is stepped over first, or all five dismissed on GitHub with the reason
"correct: steps over what it has just read".

**F. Side finding, not built.** `SECURITY.md` says "the fuzzing image is pinned by digest". That is true of the
base image the targets are built in; the two actions' own images, for building and for running, are the tag `v1`.
One sentence could say so.

**G. A Stop during a Dictate press that is still opening its app.** It presses Esc, and the dictation then begins
all the same. *Default: as planned.* Ending the dictation there too means letting go of what the other press holds,
which is the stranded key of "Not built". It needs two keys within one opening.

## Not built, and why

| Part | Why not |
|---|---|
| Every press put off and replayed after the opening | Later, not at the press; behind a prompt that stays open the Esc would come minutes late; and it would replay Copy, Lock or a second Open into whatever came forward. |
| All of `pressed()` run inside itself | Strands a held dictation key (the inner release empties what the outer press holds). |
| "The file says Assigned" as the test for keys left lent | Cries wolf after a quit or shutdown with the keypad unplugged, after a power cut and after a replug. |
| A Start-menu entry "Put my keypad's keys back" | `Tapalight.exe --quit` already does it silently, and so does a replug. |
| A modal message, or the settings window's notice line | A modal box blocks at sign-in; the notice line would be gone at the next change or stay the whole run. |
| Retrying the message until Windows accepts it | Nobody has seen what Windows answers in quiet time; a message lost once is better than one repeated every second. |
| A seed corpus for the fuzzer | Needs binary files and a zip step. The tables the rules build reach the trusting branch without one. |
| Fuzzing what Tapalight makes of JSON once read, a typed shortcut, the pipe | Each is a target of its own. `SECURITY.md` now says plainly that they are not fuzzed. |

## Not verified

- **None of this plan's code was linked or run.** All of it was type-checked in copies outside the repository, in
  its final state and in the in-between states the steps name, with the Windows toolchain. Every "FAIL" and "PASS"
  is a trace by reading. The rule texts that wrong readers report were also seen on a hand-made model, not in C++.
- Whether any real opening hands a press to the keys' window (Trial 1), and everything about `SendInput` from
  inside the shell's loop.
- Whether a modifier changed during a hold gives a second hotkey message: that would be a second Esc, today as
  well. It is trial 5 of 0.7.1.
- Everything about the message beside the clock except that the app knows when it is owed.
- Whether lent keys survive a restart, a shutdown with USB power, or sleep; and whether replugging gives every
  control its own key back (seen for the left key only).
- The Linux build of `fuzz_codex`, the dictionary being picked up, the share of time, and every rule under real
  fuzzing. Facts about ClusterFuzzLite were read at the head of its repository; the pinned action runs an image
  under the tag `v1`.
- The test counts (576, 589, 598) assume 571 today and no test added to `safer-accept` meanwhile.
