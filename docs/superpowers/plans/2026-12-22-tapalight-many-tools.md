# Many AI tools, and About: Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** The settings window and the key actions follow `allTools()`, stay usable with 20 tools, and the window has an About box.

**Architecture:** `Tool` gains a description of its desktop app and terminal; actions and `World` speak of tools instead of an `App` enum of names. The window shows tools in a fixed-height scrolling list. Links and version are constants in one header.

**Tech Stack:** C++20, Win32, LLVM-MinGW, `tests/native/check.h`, `tests/e2e.py`.

**Spec:** `docs/superpowers/specs/2026-12-22-tapalight-keys-design.md`, its last section above all.

## Global Constraints

- All Global Constraints of `docs/superpowers/plans/2026-12-22-tapalight-keys.md` hold, sizes included.
- What dictation, going to a session and the hooks do for Claude and Codex does not change. The hook entries written into settings files stay byte for byte the same.
- A `config.json` of 0.3.0 keeps every choice: actions, targets, dictation shortcuts, `Where`.
- No tool is named in `src/actions`, `src/app` or `src/core`; a test greps for it (comments and the reading of 0.3.0's settings excepted).
- Links opened by About are exactly `https://github.com/an1uk/tapalight` and `https://ko-fi.com/an1uk`.

## Review Focus

- 20 tools at 100 %, 150 % and 200 % scale: the window fits a 1080-pixel-high screen, all rows can be reached by keyboard and wheel.
- A tool with no desktop app, no links and no dictation: never offered where it cannot work, and nothing crashes.
- Two tools with the same program name, or a config naming a tool this version does not have.
- Connecting or disconnecting while scrolled: focus, position and order stay.
- The dictation shortcut of one app edited, then another chosen, then Cancel or OK.

---

### Task 1: Each tool describes its app; actions follow the tools

**Files:** Modify `src/tools/{tool.h,claude_code.cpp,codex.cpp}`, `src/actions/{action.h,ai.cpp}`, `src/app/world.cpp`, `src/core/config.{h,cpp}`, `src/app/binding_dialog.cpp` and tests as needed to keep everything building.

**Interfaces (produces):**
```cpp
// tool.h
enum class Listening { Held, Tapped };   // while its shortcut is held, or from one tap to the next
struct AiApp {
    const wchar_t *name;                              // "Claude", "Codex"
    std::span<const std::wstring_view> programs;      // lower case, e.g. claude.exe
    const wchar_t *startId;                           // in shell:AppsFolder, or nullptr
    const char *dictation; Listening listening;       // its default shortcut, or nullptr
    const wchar_t *dictationNote;                     // what the user must turn on in it
    const char *waitingLink, *newLink, *sessionLink;  // or nullptr; an id safeSessionId() allows is added to the last
};
// in Tool: const AiApp *app = nullptr;  const char *terminalDictation = nullptr;  const wchar_t *terminalNote = nullptr;
// action.h: World::front() returns struct Front { const Tool *tool = nullptr; bool terminal = false; };
//           bringForward / startApp take a const Tool & (and bringTerminalForward() is its own function)
// config.h: struct Dictation { std::map<std::string, std::string> apps, terminals;  // tool id to a shortcut that is not the default
//                              std::string where = "attention"; };                   // attention, last, or a tool id
```
- Actions `ai-open` and `ai-new` have `Detail::Tool`, with the tool id in `Binding::value`. `loadConfig` turns `ai-claude`, `ai-codex`, `ai-new-claude`, `ai-new-codex` into them, and `Dictation.Claude`, `.Codex`, `.Terminal` into the maps; a shortcut equal to the default is not stored. It writes `"Dictation": {"Apps": {}, "Terminals": {}, "Where"}`.
- `World` finds tools by program name through `allTools()`; `openLink` accepts only links that begin with the scheme of a link some tool has.
- In a terminal the dictation key is that of the tool with the latest session among those that have one, else the first that has one.

- [ ] Tests fail first: 0.3.0 settings carried over in full, round trip, unknown tool id (kept, does nothing), a tool with nothing optional, no tool named outside `src/tools`; every existing dictation test keeps its meaning. Implement, suite and e2e pass, commit.

### Task 2: The window

**Files:** Modify `src/app/{window,keys_page,binding_dialog,labels}.{h,cpp}`, `app.rc`, `resource.h`. Create `src/app/tool_list.{h,cpp}`, `src/app/about.{h,cpp}`, `src/app/version.h`, `tests/many_tools.cpp`. Modify `installer/Tapalight.iss`, `build.ps1`, `tests/e2e.py`.

- `tool_list`: a child window that scrolls (wheel, scroll bar, and to the row that gets the focus), at most 5 rows high and only as high as needed below that. A row: name, state, button; what it cannot report under it, as now. The window no longer grows with the number of tools beyond that.
- Dialog for `Detail::Tool`: a drop-down of the tools that can do it, chosen one kept. Dictation dialog: a drop-down of tools with an app or terminal dictation, its shortcut boxes, its notes, and Where (a session that needs you, the last used, or a tool). Edits to several tools are all kept by OK and all dropped by Cancel.
- About: a button left of Close, seen on both pages. The box shows the icon, "Tapalight <version>", "Shows on a FiiO KB1 when your AI coding tools need you.", "MIT licence", and two links the keyboard can reach: "Source code on GitHub" and "Support Tapalight on Ko-fi". `--simulate` records a link in `actions.txt` instead of opening it. Not opened for real in any test.
- `version.h` holds the version once, 0.3.1; `app.rc` gets a VERSIONINFO from it, and `build.ps1` passes it to Inno Setup.
- `build.ps1` also builds `build\Tapalight-many.exe` from the same sources with `tests\many_tools.cpp` in place of `src\tools\all.cpp`: 20 tools, some connected, some with nothing optional, long names. It is never copied to `dist`.

- [ ] e2e fails first, then passes, with both programs: the list, order, scrolling by keyboard, connecting the last of 20, heights, About and its two links, the dialogs. Look at pictures of every page and dialog of both programs (taken of the test copy's own windows only) and correct what looks wrong. Commit.

### Task 3: README

- Add a Ko-fi button near the top: `[![Support me on Ko-fi](https://ko-fi.com/img/githubbutton_sm.svg)](https://ko-fi.com/an1uk)`.
- Bring the window, actions, dictation and "adding an AI tool" parts up to date, still honest about what is unchecked. Say which hardware checks have now passed: F21 accepted unsaved, tap and hold told apart, a replug restoring the user's own key.
- [ ] Full `build.ps1` and e2e pass; commit.
