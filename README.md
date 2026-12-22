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

When several tasks run at once, the one that needs you wins.

## Status: early (0.1)

- Works only with a FiiO KB1 on firmware `0903`. Other models and firmware are left untouched.
- The rules and the keypad protocol were worked out with a prototype on one keypad. This app passes its
  tests and reads that keypad correctly; it has **not yet driven the lights on real hardware**.
- Failed turns (red) and terminal (CLI) sessions have not been tried.

## Install

There is no released installer yet: build `TapalightSetup.exe` as below. It is **not code-signed**, so Windows
SmartScreen will warn you: choose *More info*, then *Run anyway*. No administrator rights are needed.

Right-click the Tapalight dot by the clock and choose **Connect Claude** or **Connect Codex**. Restart any
open Claude sessions. In Codex, review and trust the new hooks when asked.

## What it changes

- **Your keypad:** lighting only, never saved to it, so unplugging and replugging restores it. Your own
  lighting is also put back when idle, paused, asleep or quit. Key assignments are not touched.
  Don't press *Save* in a keypad configuration app while a status colour is showing.
- **Your settings:** hook entries in Claude's `settings.json` and Codex's `hooks.json`, added beside your
  own. A timestamped backup is made before every change. *Disconnect* or uninstalling removes them.
- **Your privacy:** nothing leaves your PC and nothing is logged. The hook passes on event names, tool
  names and shortened IDs, never prompts, commands, file paths or replies.

## Known limits

- Amber stays on until an approved command finishes; neither app reports the approval itself.
- In Codex, a declined approval and a question asked in plain text both look like "Finished".
- The hook program takes about 12 ms. Claude runs it directly. Codex starts it through a shell, which can
  add noticeably more to each tool call; this has not been measured in Codex itself.

## Build

Needs Windows, the .NET 10 SDK, `g++` from [LLVM-MinGW](https://github.com/mstorsjo/llvm-mingw) and
[Inno Setup 6](https://jrsoftware.org/isinfo.php).

```powershell
.\build.ps1
```

Tests only: `dotnet test tests/Tapalight.Tests`. Try it without a keypad: `Tapalight.exe --simulate`.

Not affiliated with FiiO, Anthropic or OpenAI. MIT licence.
