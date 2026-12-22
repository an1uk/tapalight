# Tapalight

Lights up a **FiiO KB1** keypad to show what your AI coding tasks are doing, so you know when
**Claude Code** or **Codex** needs you without watching the screen.

| Keypad | Meaning |
|---|---|
| Your own lighting | Idle |
| Blue | Working |
| Pulsing amber | Waiting for your approval or answer |
| Green | Finished (clears after 2 minutes, or with your next prompt) |
| Red | The turn failed |

These are the default colours; you can change them. When several tasks run at once, the one that needs
you wins.

## Status: early (0.2)

0.2 is a rewrite in C++ with a settings window. Lighting the keys and restoring them has been confirmed on one
real keypad, and the installer has passed a silent install, upgrade and uninstall trial on one PC. See [What is unverified](#what-is-unverified) before relying
on it.

## Requirements

- Windows 10 1809 or later, 64-bit.
- A FiiO KB1 on firmware `0903`. Other models and firmware are left untouched.
- Claude Code, Codex, or both.

Nothing else needs installing: there is no .NET or other runtime to add.

## Install

Download `TapalightSetup.exe` from
[Releases](https://github.com/an1uk/tapalight/releases), or build it as below. It is **not code-signed**, so Windows
SmartScreen will warn you: choose *More info*, then *Run anyway*. No administrator rights are needed.

Double-click the Tapalight dot by the clock and press **Connect** beside Claude Code or Codex. Restart any
open Claude sessions. In Codex, review and trust the new hooks when asked.

**Upgrading from 0.1.0:** run the new installer. It asks the running app to restore your lighting and quit,
removes the .NET files the old version left, and keeps your connections.

**Going back to 0.1.0 is not supported.** If you must, uninstall 0.2 and replug the keypad first.

**Uninstalling** removes Tapalight's hooks, its Start with Windows entry and its own files. If your lighting
could not be restored, the saved copy of it is left in `%LOCALAPPDATA%\Tapalight` so that a later install can
put it back.

## Settings window

Double-click the tray icon, or right-click it and choose **Settings**. The tray menu also has the status,
**Pause** and **Quit**.

- **Keypad and status:** whether the keypad is found, and what is being shown.
- **AI tools:** connect or disconnect each one, and see when it was last heard from. Codex cannot report
  "Failed".
- **Lights:** a colour and pulse on or off for each status. **Try** shows that look for 3 seconds.
  **Clear "Finished" after** takes 1 to 60 minutes and applies to "Failed" too. **Defaults** puts them back.
- **Start with Windows.**

Changes apply and are stored at once. Nothing is ever saved to the keypad.

## What it changes

- **Your keypad:** lighting only, never saved to it, so unplugging and replugging restores it. Your own
  lighting is also put back when idle, paused, asleep or quit. Key assignments are not touched.
  Don't press *Save* in a keypad configuration app while a status colour is showing.
- **Your settings:** hook entries in Claude's `settings.json` and Codex's `hooks.json`, added beside your
  own. A backup is made beside the file, with the date and time in its name, before every change.
  *Disconnect* or uninstalling removes the entries.
- **Its own files:** your choices, connections and a copy of your lighting, in `%LOCALAPPDATA%\Tapalight`.
- **Your privacy:** nothing leaves your PC and events are not logged. The hook passes on event names, tool
  names and shortened IDs, never prompts, commands, file paths or replies.

## Size

Measured on one Windows 11 PC, with 0.2.0:

| | |
|---|---|
| Installer | 2.1 MB |
| Tapalight's installed files (programs and licences) | 0.71 MB |
| Private memory, idle, settings window never opened | about 2.0 MB |
| Private memory after the window has been closed | about 2.6 MB |
| Hook program, one run | about 11 ms |

The install folder is larger than Tapalight's own files because it also holds the uninstaller. Memory was
measured on a copy using the pretend keypad.

## Known limits

- Amber stays on until an approved command finishes; neither app reports the approval itself.
- In Codex, a declined approval and a question asked in plain text both look like "Finished".
- Codex starts the hook through a shell, which can add noticeably more than the figure above to each tool
  call; this has not been measured in Codex itself.
- If another program saves Claude's or Codex's settings file within a couple of milliseconds of your
  **Connect** or **Disconnect**, that save can be overwritten. The `.bak` file made at that moment holds the
  content from before it.

## What is unverified

The tests use a pretend keypad and temporary settings folders. By hand, on one real keypad, 0.2 has been seen
to show blue, pulsing amber and green, and then to put the owner's lighting back on quit. None of the
following has been tried or seen:

- Red (failed), a colour you have changed, **Try**, and unplugging the keypad while it is lit.
- The colour dialog, the tray icon, its tooltip and the first-run balloon.
- Restoring around sleep, sign-out and shutdown.
- **Start with Windows.**
- The installer's windows and error prompts (it was trialled silently), its refusal to install or uninstall
  while 0.2 is still running, and upgrading one 0.2 install over another.
- Codex hooks on a real Codex, including whether it keeps trusting them after an upgrade.
- Failed turns and terminal (CLI) sessions of Claude Code.

## Build

Needs Windows, `g++` and `windres` from [LLVM-MinGW](https://github.com/mstorsjo/llvm-mingw) on the `PATH`,
and [Inno Setup 6](https://jrsoftware.org/isinfo.php). No .NET.

```powershell
.\build.ps1              # tests, programs and dist\TapalightSetup.exe
.\build.ps1 -TestsOnly   # tests and programs into build\; Inno Setup not needed
python -I tests/e2e.py build\Tapalight.exe   # the real app with a pretend keypad (needs Python)
```

Try it without a keypad: `Tapalight.exe --simulate`.

Not affiliated with FiiO, Anthropic or OpenAI. MIT licence.
