# Tapalight: design

## Intent
Show the status of AI coding tasks (Claude Code, Codex) on a FiiO KB1 keypad's lights, so the person
knows when a task needs them without watching the screen. An installable Windows app, public on GitHub.

## Goals
- Tray app, installed per user, self-contained (nothing else to install). Not portable.
- Connects and disconnects the Claude and Codex hooks itself.
- Restores the keypad's own lighting when idle, paused, quitting or uninstalling.

## Non-goals (version 1)
Knob actions, shortcuts, overlays, other keypads, other AI apps, code signing, auto-update.

## Anti-goals
Saving anything to the keypad. Changing key assignments. Sending anything over the network.
Logging prompts, commands, paths or replies. Losing a user's other hooks or settings.

## Approaches
1. **C#/.NET 10 tray app + Inno Setup installer (chosen).** One installer, quick hooks, maintainable.
2. Package the Python prototype. Quicker, but larger and slower on every hook.
3. Windows service. No tray access from a service, needs administrator rights.

## Parts
| Project | Target | Does |
|---|---|---|
| `Tapalight.Core` | net10.0 | State rules, LED records and packets, hook settings editing, app settings. No device or UI code. |
| `Tapalight` | net10.0-windows (WinForms) | Tray icon, UDP listener, HID port, startup entry, command line. |
| `tapalight-hook` | C++ (static, LLVM-MinGW): starts in about 15 ms, against 150 ms in .NET | Reads a hook's JSON on stdin, sends the allowed fields by UDP, exits 0. Prints nothing. |
| `Tapalight.Tests` | net10.0 (xUnit) | Core tests, including a replay of anonymised real events; made-up lighting records. |

## Behaviour
- **States and priority:** idle < running < done < failed < needs attention. Colours: blue `0000FF`,
  breathing amber `FF8000` (mode byte `02`), green `00FF00`, red `FF0000`; idle is the keypad's own lighting.
- **Rules:** exactly those of the prototype (`prototype/state.py`), ported test for test.
- **Transport:** UDP to `127.0.0.1:47652`, one JSON object per datagram. (The prototype uses 47651.)
  Bad input is ignored. The hook sends only: `app`, `hook_event_name`, `tool_name`, `notification_type`,
  `source`, `reason`, `session_id`, `turn_id`, `prompt_id`, `tool_use_id`, `agent_id` (IDs cut to their
  last 8 characters), and the types of `background_tasks`.
- **Keypad:** USB VID `8089`, PID `0008`, HID usage page `FF11`, usage `2`, 64-byte reports, report ID
  `21`. Only Info (`00`) and Light (`11`, LEDs 0-3) are sent. The packet builder can only produce a read,
  or a write of a record derived from that keypad's own. Model code `0058` and firmware `0903` only.
- **The keypad's own lighting:** `%LOCALAPPDATA%\Tapalight\lighting.json` holds the four records and a
  `painted` flag, written atomically (temporary file, then replace). Flag clear or no file: whatever the
  keypad shows is the user's own, whatever its colour, and is stored before the first paint. The flag is
  set on disk before the first write and cleared only after a verified restore. Flag set: a record equal to
  a status look painted over the stored one is ours; anything else is the user's and is never overwritten.
  A corrupt file while painted: write nothing and say to unplug and reconnect. A capture needs status 0,
  56 bytes and two identical reads for all four LEDs; stale replies are flushed before each request.
- **Restoring:** on idle, pause, quit, sign-out, shutdown and sleep, and at startup if `painted` is set.
  While painted or a restore is owed, recheck every 10 s; reapply after resume. All HID access is on one
  thread. Disconnecting an app also forgets its sessions.
- **Hooks:** Claude in `settings.json` under `CLAUDE_CONFIG_DIR` or `%USERPROFILE%\.claude` (exec form:
  `command` + `args`); Codex in `hooks.json` under `CODEX_HOME` or `%USERPROFILE%\.codex`
  (`command` and `commandWindows` alike; a path that needs quoting goes through `cmd /d /c`,
  because PowerShell rejects a quoted path followed by an argument). The hook is told `claude`
  or `codex` as its argument; every entry has `"timeout": 5`. The edited path is stored and used to
  disconnect.
- **Editing settings safely:** our entries are those whose executable file name is exactly
  `tapalight-hook.exe`. Connecting replaces our old entries, so it never duplicates. Keep everything else;
  drop a group or event only if removing our entry emptied it. Comments, duplicate keys or an unexpected
  `hooks` shape: leave the file untouched and report. Keep a timestamped backup, never overwritten. Write
  atomically to the link target, after checking the file has not changed. Accept a BOM, write UTF-8 without
  one, and do not turn the user's text into `\u` escapes. Codex asks the user to trust new hooks.
- **The hook program** reads all of stdin as UTF-8 with no size limit, catches everything, always exits 0
  and opens no window.
- **Claude events:** SessionStart, SessionEnd, UserPromptSubmit, PreToolUse, PostToolUse,
  PostToolUseFailure, PermissionRequest, PermissionDenied, Notification, Elicitation, ElicitationResult,
  Stop, StopFailure, SubagentStart, SubagentStop, Interrupt. **Codex:** SessionStart, SessionEnd,
  UserPromptSubmit, PreToolUse, PostToolUse, PermissionRequest, Stop, SubagentStart, SubagentStop, Interrupt.
- **Tray:** status line; Pause; Connect/Disconnect Claude; Connect/Disconnect Codex; Start with Windows;
  Quit. Only one instance.
- **Command line:** `--quit` and `--disconnect-all`, used by the installer. They control a running app
  through a per-user named pipe, not the hook port, wait for it to finish and return an exit code. With no
  app running, `--quit` restores the keypad itself. If the UDP port cannot be bound, the app says so.
- **Installer:** Inno Setup, per user, into `%LOCALAPPDATA%\Programs\Tapalight`, no administrator rights.
  Upgrades run the installed `--quit` first. Uninstall runs `--disconnect-all` and `--quit` before removing
  files; if disconnecting fails it names the file and lets the user retry or cancel. It removes the startup
  entry and stored data, but keeps `lighting.json` if the restore failed.

## Publishing
Public repository `an1uk/tapalight`, MIT licence, commits under the GitHub no-reply address. No event
logs, lighting backups, personal paths or unrelated project files.

## Not verified
Codex's handling of the hook path (test before release,
including a user name with a space); `Interrupt` in terminal Claude older than 2.1.335 (it warns);
failure states; any KB1 other than the tested unit and firmware.
