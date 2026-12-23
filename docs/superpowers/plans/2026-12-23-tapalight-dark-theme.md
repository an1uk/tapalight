# Dark theme: Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** All of Tapalight's windows follow the light or dark app mode of Windows, also while they are open.

**Architecture:** `src/app/theme.{h,cpp}` holds the palettes, a pure decision (mode, high contrast, what Windows offers) and the work on a window. The windows forward their colour messages to it. The simulation gives the mode from its data folder, so that tests never touch the PC's own.

**Tech Stack:** C++20, Win32, LLVM-MinGW, `tests/native/check.h`, `tests/e2e.py`.

**Spec:** `docs/superpowers/specs/2026-12-23-tapalight-dark-theme-design.md`

## Global Constraints

- The Global Constraints of `2026-12-22-tapalight-keys.md` and `2026-12-22-tapalight-many-tools.md` hold.
- Light mode is drawn as before; compare pictures from before and after.
- No keypad traffic, hook, timer or disk write comes from the theme.
- Tests and tools never change or rely on the PC's real theme, contrast or registry.
- Version 0.4.0, in `src/app/version.h` alone.

## Review Focus

- The mode changes while a details dialog, an open list, the colour dialog or a message is up, or twice quickly.
- High contrast is turned on and off while a window is open, in either mode.
- A window opened from the tray after the mode changed while no window was open; the tray menu too.
- 100 %, 150 % and 200 % scale, a move between screens, and 20 tools with the list scrolled.
- Keyboard use: the focus mark on tabs, check boxes, links and buttons is visible in both modes.
- Brushes and fonts are neither leaked nor deleted while in use.

---

### Task 1: The theme and all windows

**Files:** create `src/app/theme.{h,cpp}`, `tests/native/theme_tests.cpp`; modify `src/app/{main,window,keys_page,tool_list,binding_dialog,about,tray}.cpp` and headers, `app.rc`, `resource.h`, `build.ps1`, `tests/e2e.py`.

- [ ] Failing tests first: the decision for each mix of mode, high contrast and missing functions; the contrast of every pair of colours; e2e reads pixels of the test copy's own windows (PrintWindow) in light, dark and after a change while open, for every window it can open. Implement. Unit tests, full build and e2e pass. Commit.
- [ ] Look yourself at pictures of every window in both modes, with focus on a tab, a check box, a link and a button, and with disabled controls. Put them in the scratchpad.

### Task 2: Words, version

- README: one short line on the theme under the settings window; what was seen and what was not, truthfully; the measured size and memory. Version 0.4.0.
- [ ] Unit tests, full build and e2e pass. Commit.
