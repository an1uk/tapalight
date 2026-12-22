# Tapalight Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task.

**Goal:** An installable Windows tray app that shows Claude Code and Codex task status on a FiiO KB1's lights.

**Architecture:** A device-free core (rules, lighting, settings editing) behind interfaces; a WinForms shell
that owns UDP, HID and the tray; a tiny .NET Framework hook program.

**Tech Stack:** C#, .NET 10 (`net10.0`, `net10.0-windows`), `net48` hook, xUnit, Inno Setup 6.

**Spec:** `docs/superpowers/specs/2026-12-22-tapalight-design.md`

## Global Constraints
- Never send any HID command but Info `00` and Light `11` (LEDs 0-3). No save command exists in the code.
- UDP `127.0.0.1:47652`; nothing else touches the network. No logging of prompts, commands, paths or replies.
- Tests never open a real device or touch the real user profile.
- Commits use the no-reply address already set on the repository.

## Review Focus
- Keypad unplugged mid-write, then replugged: the stored lighting survives and the status is repainted.
- Settings file with the user's own hooks in the same event and matcher group: theirs are untouched.
- Install path or user name containing spaces: both hook command forms still run.
- App crash while painted: next start restores before anything else.
- A large (>4 MB) hook payload: still forwarded.

## Tasks

### Task 1: State rules
**Files:** `src/Tapalight.Core/{HookEvent.cs, StatusBoard.cs}`, `tests/Tapalight.Tests/StatusBoardTests.cs`, `tests/.../events.jsonl`
**Produces:** `enum Status { Idle, Running, Done, Failed, Attention }`; `record HookEvent(...)` with
`static HookEvent? Parse(ReadOnlySpan<byte>)`; `StatusBoard.Handle(HookEvent, double now)`, `Status Display(double now)`,
`Status SessionStatus(string app, string session, double now)`, `Forget(string app)`.
- [ ] Port every test in `prototype/test_state.py` (same names and values), plus replay of `events.jsonl`
      (copy of `prototype/sample_events.jsonl`) and `Forget`. Run, see them fail.
- [ ] Port `prototype/state.py`. `dotnet test` passes. Commit.

### Task 2: Lighting
**Files:** `src/Tapalight.Core/{Packets.cs, Lighting.cs, LightingStore.cs}`, `tests/.../LightingTests.cs`
**Produces:** `interface ILedPort : IDisposable { byte[] Read(int i); void Write(int i, byte[] record); }`;
`Packets.ReadInfo()`, `Packets.ReadLed(int)`, `Packets.WriteLed(int, byte[] record, byte[] original)`,
`Packets.Parse(byte[] raw, byte cmd, byte index)`; `LightingStore(string path)` with `Load()`/`Save()`;
`KeypadLights(LightingStore store).Apply(ILedPort port, Status status)`, `bool Painted`.
- [ ] Tests (made-up records): packet bytes and checksum; refusal of an unknown record and of LED 4; capture of a
      user's solid green lighting; painted flag on disk before first write; restore clears it; foreign record kept;
      corrupt file while painted writes nothing; crash-while-painted restores from the store; unstable read
      refuses; port failure mid-write keeps the store. See them fail, implement, pass, commit.

### Task 3: Hook settings editing
**Files:** `src/Tapalight.Core/HookSettings.cs`, `tests/.../HookSettingsTests.cs`
**Produces:** `enum AiApp { Claude, Codex }`; `HookSettings.FilePath(AiApp, Func<string,string?> env, string home)`;
`HookSettings.Connect(string file, AiApp, string hookExe)`, `Disconnect(string file)`, `bool IsConnected(string file)`.
All throw `SettingsException(message)` and leave the file alone on anything unexpected.
- [ ] Tests: add to empty and missing file; keep the user's hooks and text (including non-ASCII, unescaped);
      connect twice gives no duplicates; disconnect restores the original content; comments, duplicate keys,
      wrong `hooks` shape refused; BOM accepted; backup made and not overwritten; Codex quoting with and without
      spaces. See them fail, implement, pass, commit.

### Task 4: Hook program
**Files:** `src/Tapalight.Hook/{Tapalight.Hook.csproj, Program.cs}`, `tests/.../HookProgramTests.cs`
**Produces:** `tapalight-hook.exe claude|codex`, sends the allow-listed JSON of the spec.
- [ ] Test runs the built exe against a UDP socket on an ephemeral port given by `TAPALIGHT_PORT`: allow-list
      only, IDs last 8, a planted secret absent, 5 MB payload forwarded, garbage exits 0 silently. Fail,
      implement, pass, commit.

### Task 5: The app
**Files:** `src/Tapalight/{Program.cs, TrayApp.cs, HidPort.cs, Control.cs, Startup.cs, tapalight.ico}`
**Consumes:** everything above.
- [ ] One HID worker thread; UDP listener; tray menu; named pipe for `--quit`; `--disconnect-all`; single
      instance; restore on quit, session end and suspend; `HKCU\...\Run` entry `Tapalight`.
- [ ] `--simulate` runs without a keypad and `--port` overrides the UDP port, for end-to-end testing.
- [ ] Build, run simulated end to end with the real hook exe, then a live keypad check. Commit.

### Task 6: Installer and release files
**Files:** `installer/Tapalight.iss`, `build.ps1`, `README.md`, `LICENSE` (MIT, `an1uk`), `.gitignore`
- [ ] `build.ps1` tests, publishes self-contained `win-x64`, builds the hook, runs ISCC. Output `dist/TapalightSetup.exe`.
- [ ] Commit.

### Task 7: Review and publish
- [ ] Independent review of the branch; fix findings with tests.
- [ ] Scan every tracked file for personal paths, names and secrets.
- [ ] `gh repo create an1uk/tapalight --public --source . --push`; check the result on GitHub.
