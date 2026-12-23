# The keypad sends Claude's dictation key: Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Holding the dictation key while Claude is in front makes the keypad itself send Right Ctrl.

**Architecture:** `AiApp` gains `bool realKeyOnly`. The engine, which owns the keypad, is told of a new front app by a WinEvent hook and lends each dictating control either its neutral key or the app's shortcut. `KeypadKeys` recognises both as its own.

**Tech Stack:** C++20, Win32, LLVM-MinGW, `tests/native/check.h`, `tests/e2e.py`.

**Spec:** `docs/superpowers/specs/2026-12-22-tapalight-keys-design.md`, its last section above all.

## Global Constraints

- All Global Constraints of `2026-12-22-tapalight-keys.md` and `2026-12-22-tapalight-many-tools.md` hold.
- Commands to the keypad stay Info 0x00, Key 0x10, Light 0x11. No Save (0x0D). `writeKey` still refuses any record but the user's own, the neutral one, and the exact shortcut record now lent.
- Record of a shortcut: first layer mode byte 0x10 = 1; 0x14 = modifiers (LCtrl 1, LShift 2, LAlt 4, LWin 8, RCtrl 0x10, RShift 0x20, RAlt 0x40, RWin 0x80); 0x15 = HID key or 0; 0x16, 0x17 = 0. Known good packet, middle key, Right Ctrl, on the user's own record: `21 92 b0 b5 3c 00 10 01 01 00 00 00 4e 0c 6c 07 08 07 08 07 64 00 00 00 01 00 00 00 10 00 00 00 03 00 ...` (restore checksum `ae b5`).
- keys.json of 0.3.0 and 0.3.1 is read; an older Tapalight that finds the new file must still be able to restore the user's own keys.
- No timer runs while nothing is owed. A front change to an app that alters nothing causes no traffic to the keypad.
- From the front change to the key being ready: at most 150 ms on the simulated keypad; read and write only the controls concerned where that is safe.

## Review Focus

- Alt+Tab away from Claude while the key is held; quit, sleep, sign-out, unplug or a crash at that moment: Right Ctrl never stays down and the user's own key comes back.
- Fast changes between apps, and a change during a write: the last one wins.
- The user, or a configurator, changes the key while it is lent: never overwritten.
- Two controls that dictate; dictation on the dial press; the user's own assignment already being Right Ctrl.
- The key reads as up in Windows while it is held (see the spec): a change of app then, and back to Claude before it is let go. The simulation needs a way to do this.
- The press that arrives as F20 just before the change to Claude is done: nothing half begun, nothing stuck.

---

### Task 1: Lend the shortcut itself

**Files:** `src/tools/{tool.h,claude_code.cpp}`, `src/core/{packets,keypad_keys,key_keeper,chord}.{h,cpp}`, `src/app/{engine,hands,world,main}.{h,cpp}`, `src/actions/ai.cpp`, tests, `tests/e2e.py` (the simulated front app is `front.txt`; give the simulation its own way to notice a change).

- [ ] Failing tests first, for every line of the spec section and of Review Focus. Implement. Unit tests, full build and e2e pass. Commit.

### Task 2: Words, version

**Files:** `src/app/{binding_dialog,labels}.cpp`, `src/tools/claude_code.cpp`, `src/app/version.h` (0.3.2), `README.md`, tests.

- Claude's note: `In Claude, open Settings, Desktop app, Quick write and turn on "Dictate anywhere". Hold the key while you speak.`
- README: the same path, why the keypad sends this key itself, that going to Claude takes one press and dictating the next, and what was seen on 2026-12-23: words appear in Claude with the key from the keypad, and nothing happens with one from a program.
- [ ] Unit tests, full build and e2e pass; look at pictures of the dialog. Commit.
