# Tapalight 0.2: native rewrite, settings window, one file per AI tool

This replaces the implementation described in `2026-12-22-tapalight-design.md`. Where this document says
nothing about a behaviour, that document and the C# code and tests at version 0.1.0 still define it.
Lines marked **(call)** were decided by the author of this design, not by the owner.

## Intent
Tapalight shows the status of AI coding tasks on a FiiO KB1 keypad's lights. The owner wants it as light
as possible, configurable from a window rather than only a tray menu, and built so that further AI coding
tools can be added without reworking the app.

## Goals
- C++, using Windows' own interface functions. Nothing for the user to install besides Tapalight.
- A settings window.
- Each supported tool described in its own source file.
- Everything version 0.1.0 does, with the same safety behaviour.
- Targets **(call)**: Tapalight's own files under 2 MB, installer under 4 MB, idle private memory under
  5 MB, hook start no slower than today (about 12 ms). The install folder will be around 5 MB, because
  Inno Setup's uninstaller alone is about 4 MB.

## Non-goals
Adding tools beyond Claude Code and Codex in this release **(call)**. Loading plugins at run time.
Per-key colours, pulse speeds, knob actions, shortcuts, overlays, other keypads, code signing, auto-update,
translations.

## Anti-goals
Saving anything to the keypad. Changing key assignments. Sending anything over the network. Logging
prompts, commands, paths or replies. Losing a user's other hooks or settings. Leaving a status colour on
the keypad that the app can no longer recognise as its own.

## Constraints
Windows 10 1809 or later, x64 **(call)**. Built with the tools on the owner's PC: LLVM-MinGW (`g++`,
`windres`) and Inno Setup 6. No MSVC. Public MIT repository, so third-party code must be permissively
licensed. Nothing shipped may contain the builder's folder names (the build already checks this).

## Approaches
1. **C++ with Win32 (chosen by the owner).** Smallest and uses least memory; no runtime to install.
   Costs a rewrite of about 1,400 lines, including the settings editing.
2. C# on .NET Framework 4.8. Small download and keeps most code, but about 22 MB private memory idle
   against about 2 MB for a C++ skeleton.
3. C# .NET 10, runtime not bundled. No rewrite and a 2 MB download, but users must install .NET.

Rust would be about as small; it is not installed and was not measured.

## Shape

| Part | Does |
|---|---|
| `src/core` | Status rules, LED records and packets, settings-file editing, app configuration. No windows, no device. |
| `src/tools/claude_code.cpp`, `src/tools/codex.cpp` | Everything specific to one tool. |
| `src/app` | Tray icon, settings window, UDP listener, keypad over HID, command line. |
| `src/hook` | The small program the tools run. |
| `tests` | Core tests and hook tests. |

`Tapalight.exe` and `tapalight-hook.exe` keep their names, install folder and installer identity.

## One file per tool
A tool file provides:
- **id** (`claude`, `codex`; also the hook's argument) and **display name**;
- **settings file**: the environment variable and the default location;
- **events** it registers for, and the **hook entry** to write for a given path to `tapalight-hook.exe`;
- **which statuses it can report**, so the window can show gaps for tools that cannot say "needs you";
- **the note** to show after connecting;
- **translation** from the fields the hook forwards to Tapalight's own event (same vocabulary as today:
  UserPromptSubmit, PreToolUse, PermissionRequest, Stop and so on), including its quirks, such as Codex's
  short-lived helper forks. The status rules never test which tool an event came from.

Connecting by merging entries into a JSON file, with backup, is shared code that both tools use. A tool that
needs something else (its own script file, a command line in a YAML file) replaces connect and disconnect in
its own file. None of those other methods is built now. Adding a tool means adding its file and one line in
the list of tools; the window and tray follow the list.

Each tool also has a small data-only header (id, and any extra field names the hook should forward) that the
hook and the app both include from one list; the hook takes in none of the settings-editing code. The hook
matches its argument against that list, and an empty or unknown argument means `claude`, as today. It never
forwards prompt, command, path or reply text.

Codex's helper forks become a general "provisional helper" flag that its translation sets on SessionStart.
The status rules keep their fork memory and 15-second hiding, keyed on that flag.

## Behaviour carried over unchanged
Status priority and every timing and ordering rule; the keypad's USB identity, model and firmware check and
read-back verification; only the Info and Light commands, never Save; UDP on `127.0.0.1:47652` and
`TAPALIGHT_PORT`; the hook entries written into Claude's and Codex's files, **byte for byte the same**, so an
upgraded user need not reconnect or re-trust; the rules for editing those files safely; restoring on idle,
pause, quit, sign-out, shutdown, sleep and at startup; one instance; `--quit`, `--disconnect-all`,
`--probe`, `--simulate`, `--port` and `TAPALIGHT_DATA`.

Three details a port could easily lose:
- **Text and paths** are wide (UTF-16) everywhere: paths, environment variables, registry, command line.
  Text is UTF-8 only inside JSON. The profile folder comes from `SHGetKnownFolderPath`.
- **The Codex command** takes the bare form only if every UTF-16 unit of the path is a Unicode letter, mark
  or number, or one of `_-.:\/~` (surrogates are not). Anything else goes through `cmd /d /c`; the same
  characters are refused as today.
- **Sleep and shutdown** messages reach only a top-level window, so a hidden one (not a message-only window)
  handles them and waits, with a time limit, for the keypad thread to confirm the restore before returning.

## Settings-file editing
The JSON reader and writer keep member order and each number's original text, refuse comments, trailing
commas, duplicate keys and invalid UTF-8, and limit depth as today. An off-the-shelf library that rewrites
numbers or accepts duplicates is not acceptable; a small one of our own is expected **(call)**. Output
layout matches 0.1.0's (two spaces, the file's line endings, final newline). The one allowed difference:
the user's own characters are written as they are, never as `\u` escapes.

Before porting, C# tests are added for rules that have none: a linked settings file is edited at its target,
a change between reading and replacing aborts, a backup never overwrites another, and a UTF-16 file holding
our entry is refused with a message.

## Settings window
Opened by double-clicking the tray icon or from its menu. The menu keeps the status line, Pause, Settings
and Quit; connect, disconnect and Start with Windows move into the window.

```
+- Tapalight ----------------------------------------------+
| Keypad: connected                        Status: Working  |
|                                                           |
| AI tools                                                  |
|  Claude Code   Connected, last event 3 s ago [Disconnect] |
|  Codex         Connected, nothing heard yet  [Disconnect] |
|                Cannot report "Failed"                     |
|                                                           |
| Lights                                                    |
|  Working     [colour]  [ ] pulse   [Try]                  |
|  Needs you   [colour]  [x] pulse   [Try]                  |
|  Finished    [colour]  [ ] pulse   [Try]                  |
|  Failed      [colour]  [ ] pulse   [Try]                  |
|  Clear "Finished" after [ 2 ] minutes    [Defaults]       |
|                                                           |
| [x] Start with Windows                          [Close]   |
+-----------------------------------------------------------+
```

- Changes apply and are stored at once; there is no Save button, which could be mistaken for saving to the
  keypad **(call)**.
- The colour is picked with the standard Windows colour dialog. Pulse is on or off, at the one speed
  tested as usable **(call)**.
- Each tool shows one of: connected, not connected, or a problem with its message (for example a settings
  file that cannot be read). Below it, any status that tool cannot report.
- "Keypad" shows connected, not found, more than one, untested firmware, or restore owed. While the window is
  open the app checks every few seconds by asking only for device information **(call)**.
- A colour or pulse change repaints at once.
- **Try** shows that look for 3 seconds **(call)**. The preview belongs to the keypad thread, not the window,
  uses the same safe path as a real status, and ends by applying the real state (your own lighting when idle
  or paused). It is allowed while paused, unavailable while asleep, signing out or quitting, and cancelled by
  a real "needs you".
- "Clear Finished after" also applies to Failed, as today; 1 to 60 minutes **(call)**.
- A keypad or settings-file problem is shown as text in the window, and in the tray tooltip.
- Scales correctly with Windows display scaling and works from the keyboard.

## Configurable colours and safety
Today the app recognises its own paint by comparing with four fixed looks. With editable looks:
- Before any write, the lighting file records the user's own records **and every record the app is about to
  write**. A record is ours only if it equals one of those. Entries accumulate until a verified restore.
- So changing a colour, or crashing, while the keypad is lit still ends in a correct restore.
- A damaged lighting file must not let a status colour be saved as the user's own. A second, separate file
  keeps every look ever written (the defaults included) and is only added to. If the lighting file cannot be
  read and any key shows one of those looks, nothing is written and the app says to replug. Both files are
  flushed to disk before the keypad is written.
- The packet builder still writes only a copy of the keypad's own record with mode `00` or `02` and a colour.

## Upgrading from 0.1.0
The 0.2.0 installer asks the running app to quit and restore, removes the .NET files the old version left,
and installs over it.
- **Lighting:** the new state has a new file name, `lighting2.json`. The app takes over the old
  `lighting.json` (`{"Painted", "Records"}`; if painted, the four default looks count as ours) and then removes
  it, so an older version can never mistake a custom colour for something to leave behind **(call)**.
- **Connections:** `connections.json` keeps the keys `Claude` and `Codex`, so stored settings paths survive.
- **Configuration:** `%LOCALAPPDATA%\Tapalight\config.json`. Missing or damaged means defaults, and a damaged
  file is kept aside **(call)**. Uninstalling removes it and the new files, keeping the lighting files only if
  the restore failed.
- Going back to 0.1.0 is not supported: replug the keypad first **(call)**.

## Checking the port
- The C# tests are ported one for one and seen to fail before the code exists, with added tests for custom
  colours with a damaged file, the preview, upgrading from 0.1.0's files, and paths with accented, combining,
  non-Latin and spaced names (expected commands generated from the C#).
- Before the C# is deleted, both versions are fed the same inputs (the recorded events, generated event
  sequences, and a set of awkward settings files) and must give the same statuses and the same file contents.
- Release check as for 0.1.0: tests, a simulated-keypad run of the real app, trial install, upgrade from
  0.1.0 and uninstall in redirected folders, then a test on the owner's keypad.

## Left to the builder
File layout inside each part; dialog resources or code for the window; how the app is asked to quit (must
stay per-user and report whether lighting was restored); test framework; build script details.

## Not verified
That a 2 MB install and 5 MB memory hold for the full app (measured only on a skeleton: 348 KB, 2 MB).
Whether Codex keeps trusting unchanged hook entries across an upgrade. Everything listed as unseen in the
README: amber on hardware from this app, Codex itself, sleep and shutdown.
