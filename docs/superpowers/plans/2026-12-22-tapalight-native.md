# Tapalight 0.2 Native Rewrite Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Replace the C#/.NET Tapalight with a small C++ Win32 app that has a settings window and one source file per AI tool.

**Architecture:** A core library with no windows or devices (rules, lighting, settings editing, configuration), tool files that plug into it, a Win32 app (tray, window, HID, UDP) and the hook program. The C# stays in the tree as the reference until Task 11 proves both behave alike.

**Tech Stack:** C++20, Win32, LLVM-MinGW (`g++`, `windres`), PowerShell build script, Inno Setup 6. No third-party libraries. C# and Python only for the temporary parity check and test scripts.

**Spec:** `docs/superpowers/specs/2026-12-22-tapalight-native-design.md`. Behaviour it does not mention is defined by the C# code and tests at tag `v0.1.0`.

## Global Constraints
- Work on branch `native`. Commit after each task. Do not push or release without the owner's yes.
- Commit messages end with `Co-Authored-By: Claude Sonnet 5.6 <noreply@anthropic.com>`.
- Only HID commands Info `00` and Light `11`. Never Save. Model `0058`, firmware `0903` only.
- No automated test or script opens the real keypad or reads or writes the real `.claude`, `.codex` or `%LOCALAPPDATA%\Tapalight`: use `--simulate`, `TAPALIGHT_DATA`, `CLAUDE_CONFIG_DIR`, `CODEX_HOME`, `TAPALIGHT_PORT`. Use ports other than 47652; the owner's app is running, and no test may stop it, message it or be blocked by it.
- Nothing is downloaded or installed on the owner's PC without asking.
- Paths, environment variables, registry and command line are UTF-16; UTF-8 only inside JSON and UDP.
- Compile flags: `-std=c++20 -Os -flto -ffunction-sections -Wl,--gc-sections -s -static -municode -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0A00 -Wall -Wextra -Werror -ffile-prefix-map=<repo>=.`
- Add `-mwindows` for `Tapalight.exe` and `tapalight-hook.exe` only, and check their subsystem is GUI. `tests.exe` and `parity.exe` are console programs with `int wmain(int, wchar_t**)`.
- Every exception and problem string is UTF-8, built with `utf8(path.native())` and shown with `wide()`. Never call `path::string()`.
- Test copies never open the real keypad, write the real autostart value or change the owner's display settings.
- Windows 10 1809 or later, x64. Targets: own files under 2 MB, installer under 4 MB, idle private memory under 5 MB, hook about 12 ms.
- Version `0.2.0`. `Tapalight.exe`, `tapalight-hook.exe`, install folder and installer `AppId` unchanged.

## Review Focus
- Explorer restarts: the tray icon comes back (handle `TaskbarCreated`). Task 10.
- The data folder is unwritable or the disk is full: nothing is written to the keypad and a problem is shown. Task 5.
- `config.json` hand-edited with a bad colour or minutes 0 or 9999: defaults or clamped, never a crash. Task 6.
- Keypad unplugged during **Try** or with the window open: "not found" shown, restore stays owed, no crash. Task 6.
- A settings file locked or open exclusively by another program at Connect: message, file unchanged. Task 7.

## File Structure
```
src/core/    text, json, status, looks, packets, port, lighting, controller, config, settings  (.h + .cpp)
src/tools/   tool.h, list.h, all.cpp, claude_code.{h,cpp}, codex.{h,cpp}
src/app/     main, engine, hid_port, control, connections, tray, window  (.h + .cpp), app.rc, resource.h, app.manifest, tapalight.ico
src/hook/    hook.cpp
tests/native/  check.h, main.cpp, one *_tests.cpp per core file, hook_tests.cpp
tests/         e2e.py, parity/
```
All code is in namespace `tl`. `build.ps1 -TestsOnly` builds `build\tests.exe` and `build\tapalight-hook.exe` and runs the tests; plain `build.ps1` also builds the app and installer. `build\tests.exe <substring>` runs matching tests.

**Porting rule** used below: "port `XTests`" means one native test per C# test or theory case in `tests/Tapalight.Tests/XTests.cs` at `v0.1.0`, same name, same inputs, same expected values, written and seen to fail before the code.

---

### Task 1: Branch, test harness, missing C# tests

**Files:** Create `tests/native/check.h`, `tests/native/main.cpp`, `installer/removed-in-0.2.txt`. Modify `build.ps1`, `tests/Tapalight.Tests/HookSettingsTests.cs`, `src/Tapalight.Core/HookSettings.cs`.

**Produces:** `TEST(name) { }`, `CHECK(expr)`, `REQUIRE(expr)`, `CHECK_THROWS(expr, Type)`; `tests.exe` exits 0 only if all pass and prints failing test names with file and line.

- [ ] Create branch `native`.
- [ ] Copy the 0.1.0 `dist\TapalightSetup.exe` to `old\` and add `old/` and `build/` to `.gitignore` before the first commit; Task 12 upgrades from it.
- [ ] With a throwaway .NET program, generate `src/tools/codex_path_chars.h`: a `constexpr` range table of every BMP code unit matching `[\p{L}\p{M}\p{N}]` as .NET does. Commit it.
- [ ] Before anything rebuilds `dist`, write every top-level entry of the 0.1.0 `dist\app` except `Tapalight.exe`, `tapalight-hook.exe`, `LICENSE`, `THIRD-PARTY-NOTICES.txt` to `installer/removed-in-0.2.txt`, one per line.
- [ ] Write `check.h` and `main.cpp` with one deliberately failing test; run; see it reported and exit code 1; remove it.
- [ ] Add C# tests (expose `Edit` through `InternalsVisibleTo` if needed, and an injectable clock for the backup name): `A_linked_settings_file_is_edited_at_its_target` (skip with a message if Windows refuses to create the link), `A_change_between_read_and_replace_aborts`, `A_backup_never_overwrites_another`, `A_utf16_file_with_our_entry_is_refused`, and `Golden_codex_commands` for folders `plain`, `José`, `Jose` + U+0301, `中文`, U+1F600, `John Smith`, `O'Brien`, asserting the exact command string.
- [ ] `dotnet test tests/Tapalight.Tests`: all pass, any skip reported. Commit.

### Task 2: Text and JSON

**Files:** Create `src/core/text.{h,cpp}`, `src/core/json.{h,cpp}`, `tests/native/json_tests.cpp`.

**Produces:**
- `std::string utf8(std::wstring_view)`, `std::wstring wide(std::string_view)` (throws `std::invalid_argument` on invalid UTF-8).
- `struct Json { enum class Kind {Null,Bool,Number,String,Array,Object}; Kind kind; bool boolean; std::string text; std::vector<Json> items; std::vector<std::pair<std::string,Json>> members; Json* find(std::string_view); }` — `text` is the decoded string, or the number's original token.
- `std::optional<Json> parseJson(std::string_view, int maxDepth = 64)`; `std::string writeJson(const Json&, std::string_view newline)`.

- [ ] Failing tests:
```cpp
TEST(numbers_keep_their_text) {
    auto j = parseJson("[1.50,1e3,-0,123456789012345678901234567890]");
    REQUIRE(j); CHECK(writeJson(*j, "\n") == "[\n  1.50,\n  1e3,\n  -0,\n  123456789012345678901234567890\n]");
}
TEST(strict_input_is_required) {
    for (auto bad : {"{\"a\":1,\"a\":2}", "{\"a\":1,\"\\u0061\":2}", "{}//x", "[1,]", "{} x", "\"\xff\"", ""}) CHECK(!parseJson(bad));
}
TEST(user_text_is_written_unescaped) { CHECK(writeJson(*parseJson("\"\\u00e9\\ud83d\\ude00 <&>\""), "\n") == "\"é😀 <&>\""); }
TEST(empty_containers_and_order) { CHECK(writeJson(*parseJson("{\"b\":{},\"a\":[]}"), "\r\n") == "{\r\n  \"b\": {},\r\n  \"a\": []\r\n}"); }
TEST(depth_is_limited) { CHECK(!parseJson(std::string(65, '[') + std::string(65, ']'))); }
```
- [ ] Run, see failures. Implement. Control characters below U+0020 are written as `\b \t \n \f \r` or `\u00XX`. Run, all pass. Commit.

### Task 3: Events and status rules

**Files:** Create `src/core/status.{h,cpp}`, `tests/native/status_tests.cpp`.

**Consumes:** `parseJson`.
**Produces:**
- `enum class Status { Idle, Running, Done, Failed, Attention };`
- `struct Event { std::string tool, name, session; std::optional<std::string> turn, toolName, toolUseId, agent, source, notification; std::vector<std::string> tasks; bool provisionalHelper = false; };`
- `std::optional<Event> parseEvent(std::string_view datagram)` — as `HookEvent.Parse`; `tool` comes from `app`.
- `class StatusBoard { void forget(std::string_view tool); void handle(const Event&, double now); Status sessionStatus(std::string_view tool, std::string_view session, double now) const; Status display(double now) const; void setDoneTimeout(double seconds); };` default 120.

- [ ] Port `StatusBoardTests`, including `Replay_of_real_events` over `tests/Tapalight.Tests/events.jsonl`. The fork tests set `provisionalHelper` on the SessionStart instead of relying on `tool == "codex"`; no rule in `status.cpp` mentions a tool name. The replay test sets `e.provisionalHelper = e.name == "SessionStart" && e.source == "fork"` on each parsed event (Task 7 replaces this with `readEvent`).
- [ ] Add `TEST(done_timeout_is_adjustable)`: with 600, Done is still shown at 599 s and Idle at 601 s.
- [ ] Run, fail; implement from `StatusBoard.cs`; pass; commit.

### Task 4: Looks, packets, simulated port

**Files:** Create `src/core/looks.{h,cpp}`, `packets.{h,cpp}`, `port.h`, `tests/native/packet_tests.cpp`.

**Produces:**
- `using Record = std::array<uint8_t,56>; using Packet = std::array<uint8_t,64>; constexpr int kLeds = 4;`
- `struct Look { uint8_t mode, r, g, b; bool operator==(const Look&) const = default; };`
- `struct Looks { Look running{0,0,0,255}, attention{2,255,128,0}, done{0,0,255,0}, failed{0,255,0,0}; std::optional<Look> of(Status) const; };` (`Idle` gives `nullopt`)
- `Record paint(const Record& original, Look)`; `bool shows(const Record&, Look)` (first slot: bytes `0x10`, `0x11`==0, `0x14..0x16`).
- `Packet readInfoPacket(); Packet readLedPacket(int); Packet writeLedPacket(int, const Record& record, const Record& original);` `std::optional<std::pair<int,std::vector<uint8_t>>> parseReply(const Packet&, uint8_t command, int index);`
- `struct PortError : std::runtime_error; struct Unsupported : std::runtime_error;`
- `struct LedPort { virtual ~LedPort() = default; virtual Record read(int) = 0; virtual void write(int, const Record&, const Record& original) = 0; };` and `class SimulatedPort : public LedPort` with public `records`, `failOnce`, matching `SimulatedPort.cs`.

- [ ] Port the packet tests and `Attention_is_fast_breathing_amber...` from `LightingTests`.
- [ ] Replace "unknown record" refusal with:
```cpp
TEST(only_the_first_slot_mode_and_colour_may_differ) {
    Record o = sample(1), ok = paint(o, {2,9,8,7});
    writeLedPacket(0, ok, o); writeLedPacket(0, o, o);
    Record mode = ok; mode[0x10] = 1;  CHECK_THROWS(writeLedPacket(0, mode, o), std::invalid_argument);
    Record other = ok; other[0] ^= 1;  CHECK_THROWS(writeLedPacket(0, other, o), std::invalid_argument);
    CHECK_THROWS(writeLedPacket(4, o, o), std::invalid_argument);
}
```
- [ ] Run, fail; implement; pass; commit.

### Task 5: Saved lighting and keypad painting

**Files:** Create `src/core/lighting.{h,cpp}`, `tests/native/lighting_tests.cpp`.

**Consumes:** Task 4, `parseJson`, `writeJson`.
**Produces:**
- `struct Saved { bool painted; std::array<Record,kLeds> originals; std::array<std::vector<Record>,kLeds> written; };`
- `struct Damaged : std::runtime_error;`
- `class LightingStore { explicit LightingStore(std::filesystem::path folder); std::optional<Saved> load(); void save(const Saved&); std::vector<Look> everWritten(); void remember(Look); std::filesystem::path location() const; };`
- `class KeypadLights { explicit KeypadLights(LightingStore&); bool painted(); void apply(LedPort&, std::optional<Look>); };` (`nullopt` restores).

Files: `lighting2.json` = `{"Painted":bool,"Records":[4 hex],"Written":[[hex…]×4]}`; `looks.json` = `["MMRRGGBB",…]`, only added to, starting with the four defaults. Both written to a temporary file, `FlushFileBuffers`, then `MoveFileExW` replace. Order before any keypad write: `remember`, then `save`. A record is ours only if it equals that LED's original or one of its `written`.
Takeover: `load()` with no `lighting2.json` reads a 0.1.0 `lighting.json` (if painted, `written` = the four default paints), saves it as `lighting2.json`, then deletes the old file. An unparseable `lighting.json` makes `load()` throw `Damaged` and is kept. A damaged `looks.json` is never replaced by less than it held: keep it aside, and treat the lighting as untrusted if any key shows a default look or one in `config.json`.

- [ ] Port the remaining `LightingTests` (the fake port gains `BeforeWrite`, `FailAfterWrites`, `Unstable`).
- [ ] Add, each with its assertions:
```cpp
TEST(changing_a_colour_while_painted_still_restores)      // apply blue, apply {0,1,2,3}, apply nullopt: records == originals
TEST(crash_between_save_and_write_restores_both_colours)  // clear Writes, FailAfterWrites=2 on the second colour; CHECK keys 0,1 show the new colour and 2,3 the old; new store, restore: records == originals
TEST(damaged_file_with_a_custom_colour_showing_writes_nothing) // apply {0,1,2,3}; overwrite lighting2.json with "x"; apply blue throws, no writes, message contains the file path
TEST(a_painted_0_1_0_file_is_taken_over)                  // old lighting.json + keypad showing default blue: restore returns originals; lighting.json gone
TEST(a_painted_0_1_0_custom_name_is_never_left_behind)    // after takeover, save() never recreates lighting.json
TEST(damaged_0_1_0_file_with_blue_showing_writes_nothing)
TEST(damaged_looks_file_is_not_replaced)
TEST(damaged_message_names_a_file_in_a_Chinese_named_folder)
TEST(unwritable_data_folder_means_no_keypad_write)        // folder path is an existing file: apply throws, port.writes empty
```
- [ ] Run, fail; implement; pass; commit.

### Task 6: Controller and configuration

**Files:** Create `src/core/controller.{h,cpp}`, `config.{h,cpp}`, `tests/native/controller_tests.cpp`, `config_tests.cpp`.

**Produces:**
- `struct Config { Looks looks; int clearMinutes = 2; };` `Config loadConfig(const std::filesystem::path& folder); void saveConfig(const std::filesystem::path& folder, const Config&);`
- `using Connect = std::function<std::unique_ptr<LedPort>()>;`
- `class Controller { Controller(StatusBoard&, KeypadLights&, Connect); void setLooks(const Looks&); void setPaused(bool); void preview(Status, double now); void suspend(); void resume(); void quietUntil(double); void tick(double now); bool restore(); Status shown() const; bool paused() const; std::optional<std::string> problem() const; };`

`config.json`: `{"ClearMinutes":2,"Looks":{"Running":{"Colour":"0000FF","Pulse":false},"Attention":…,"Done":…,"Failed":…}}`. Pulse means mode `02`. Minutes are clamped to 1..60; a bad field takes its default; an unparseable file is renamed `config.damaged.json`.
Controller: recheck every 10 s as `Controller.cs`. `suspend`/`quietUntil` stop painting and previews. A preview lasts 3 s, works while paused, is cancelled when `board.display` is `Attention`, and on ending applies the real state at once. `setLooks` repaints on the next tick. The controller catches `std::exception`, including filesystem errors from the store, and reports it in `problem()`.

- [ ] Port `ControllerTests`.
- [ ] Add: `preview_shows_for_three_seconds_then_the_real_state`, `preview_while_paused_returns_to_own_lighting`, `needs_you_cancels_a_preview`, `no_preview_or_paint_while_suspended_or_quiet`, `a_new_look_is_painted_without_a_status_change`, `unplugged_during_a_preview_keeps_the_restore_owed`; config: `round_trip`, `missing_file_gives_defaults`, `bad_colour_and_minutes_are_defaulted_or_clamped`, `damaged_file_is_kept_aside`.
- [ ] Run, fail; implement; pass; commit.

### Task 7: Tools and settings editing

**Files:** Create `src/tools/{tool.h,list.h,all.cpp,claude_code.h,claude_code.cpp,codex.h,codex.cpp}`, `src/core/settings.{h,cpp}`, `tests/native/settings_tests.cpp`.

**Produces:**
- `claude_code.h` / `codex.h`, data only: `inline constexpr HookTool hook{"claude", {}, {}};` where `struct HookTool { std::string_view id; std::span<const std::string_view> extraNames, extraIds; };`. `list.h`: `inline constexpr std::array kHookTools{claude::hook, codex::hook};`
- `struct Tool { const HookTool* hook; const wchar_t* name; std::string_view storageKey; const wchar_t *variable, *folder, *file; std::span<const std::string_view> events; Json (*entry)(const std::wstring& hookExe); void (*translate)(Event&); const wchar_t *cannotReport, *connectedNote; void (*connect)(const std::filesystem::path&, const Tool&, const std::filesystem::path& hookExe); void (*disconnect)(const std::filesystem::path&); };` `std::span<const Tool* const> allTools(); const Tool* findTool(std::string_view id);`
- `struct SettingsError : std::runtime_error;` `void connectHooks(…)`, `void disconnectHooks(const path&)` (the defaults for `connect`/`disconnect`), `enum class Link {Connected, NotConnected, Problem}; std::pair<Link,std::string> linkState(const path&); std::filesystem::path settingsFile(const Tool&, const Env&, const std::filesystem::path& home);` with `using Env = std::function<std::optional<std::wstring>(const wchar_t*)>;`

Values from `HookSettings.cs` and `TrayApp.cs`: storage keys `Claude`, `Codex`; both event lists; both entry shapes and key order; connected notes; Codex `cannotReport` = `Failed`, Claude empty. Codex translate sets `provisionalHelper` when `name == "SessionStart" && source == "fork"`.
`std::optional<Event> readEvent(std::string_view datagram)` (in `all.cpp`) runs `parseEvent` then the tool's `translate`; the engine and `parity.cpp` use only this.
`Tool` also has `std::pair<Link,std::string> (*linkState)(const std::filesystem::path&)`, defaulting to the JSON one.
Codex command: bare `path codex` only if every UTF-16 unit is Unicode letter, mark or number (the table in `codex_path_chars.h`; surrogates fail) or one of `_-.:\/~`; else `cmd /d /c "path" codex`; refuse ``&<>()@^|%!$`"``.

- [ ] Port `HookSettingsTests` including Task 1's new cases and the golden strings.
- [ ] Add `a_locked_settings_file_is_reported_and_unchanged` (hold it open with share mode 0), `link_state_reports_a_problem_with_its_message` (in a Chinese-named folder), `translate_marks_codex_forks_only`, `a_codex_fork_through_readEvent_stays_idle` (SessionStart source=fork then UserPromptSubmit gives Idle), and `codex_path_chars_match_dotnet` over all 65536 units against a list saved by Task 1.
- [ ] Run, fail; implement (backup, atomic replace, link target, changed-file check as `Edit`); pass; commit.

### Task 8: Hook program

**Files:** Modify `src/hook/hook.cpp`. Create `tests/native/hook_tests.cpp`.

**Consumes:** `kHookTools`.

- [ ] Port `HookProgramTests` (spawn `build\tapalight-hook.exe`, write stdin, receive on a `TAPALIGHT_PORT` socket).
- [ ] Add `unknown_or_missing_argument_is_claude` and `an_ordinary_run_never_forwards_prompt_command_path_or_reply`.
- [ ] Change argument matching to `kHookTools`, adding each tool's `extraNames`/`extraIds` to the allow-list. Both the native tests and `dotnet test` pass. Time 50 runs with `TAPALIGHT_PORT` set to an unused port; report the median. Commit.

### Task 9: App without a window

**Files:** Create `src/app/{main.cpp,engine,hid_port,control,connections}.{h,cpp}`, `app.manifest`, `tests/e2e.py`. Modify `build.ps1`.

**Produces:**
- `std::unique_ptr<LedPort> openKeypad(); enum class Keypad {Connected, NotFound, MoreThanOne, Untested, Error}; Keypad checkKeypad();` (Info only).
- `class Engine { Engine(int port, std::filesystem::path data, Connect, std::function<Keypad()> check, std::function<void()> changed); void start(); void setPaused(bool); void forget(std::string tool); void sleep(); void wake(); void endingSession(); bool stop(); void setConfig(const Config&); void preview(Status); void setWindowOpen(bool); Snapshot snapshot(); };` `struct Snapshot { Status shown; bool paused, restoreOwed; std::optional<std::string> problem; std::optional<Keypad> keypad; std::map<std::string,double> secondsSinceHeard; };`
- `class Connections` with `linkState`, `connect`, `disconnect` per `Tool`, `startsWithWindows`, `setStartsWithWindows`, as `Connections.cs`.
- When `TAPALIGHT_DATA` is set, the mutex and pipe names get a suffix made from that folder, so a test copy is independent of the installed app.
- With `--simulate`, `check` returns `Connected` and nothing enumerates HID. With `TAPALIGHT_DATA` or `--simulate`, `setStartsWithWindows` does nothing.
- The listener reads datagrams with `readEvent`.
- Control pipe `\\.\pipe\Tapalight-<user>`, current user only; request `quit`, reply `restored <pid>` or `failed <pid>`. Mutex `Local\Tapalight`. Options and exit codes as `Program.cs`.

- [ ] Write `tests/e2e.py` (run with `python -I`, takes the exe path): start with `--simulate --port 47693` and a temporary `TAPALIGHT_DATA`; send UserPromptSubmit, PreToolUse, PermissionRequest, PostToolUse, Stop, SessionEnd through the hook; assert `lighting2.json` `Painted` is true after each of the first five and false after SessionEnd; second copy exits 0; send UserPromptSubmit again and wait for `Painted` true; `--quit` exits 0, the app ends, `Painted` false; `--quit` with nothing running exits 0; `--disconnect-all` in empty `CLAUDE_CONFIG_DIR`/`CODEX_HOME` exits 0 and creates nothing.
- [ ] Run against a stub exe, see it fail.
- [ ] Implement from `Engine.cs`, `HidPort.cs`, `Control.cs`, `Program.cs`. One thread owns board, controller and keypad. `sleep`, `endingSession` and `stop` block up to 8 s for the restore. A hidden top-level window (not `HWND_MESSAGE`) receives `WM_POWERBROADCAST`, `WM_QUERYENDSESSION`, `WM_ENDSESSION`.
- [ ] e2e passes. Commit.

### Task 10: Tray and settings window

**Files:** Create `src/app/{tray,window}.{h,cpp}`, `app.rc`, `resource.h`. Move `src/Tapalight/tapalight.ico` to `src/app/` (copy it now; Task 11 deletes the original) and point `SetupIconFile` in `Tapalight.iss` at it. Modify `main.cpp`, `app.manifest`.

**Consumes:** `Engine`, `Connections`, `allTools()`, `Config`.

Layout, labels and behaviour exactly as the spec's "Settings window" section. Tray menu: status line, Pause, Settings…, Quit; double-click opens the window; tooltip and dot colours as `TrayApp.cs` (the dot follows the configured colour); first-run balloon `Double-click this icon to connect your AI tools.` After a successful connect, show `connectedNote` in a message box. The tooltip and window show `Snapshot.problem`, or failing that any tool's `Link::Problem`. A dialog resource; tool rows created from `allTools()`; per-monitor-v2 DPI and common controls 6 in the manifest; colour button opens `ChooseColorW`; minutes 1..60; every change calls `saveConfig` and `Engine::setConfig`. Tool row text: `Connected, last event <n> s ago` / `Connected, nothing heard yet` / `Not connected` / `Problem: <message>`. "Try" disabled while the keypad is not connected.

- [ ] Add `tool_row_text`, `keypad_line_text` and `tray_tooltip_text` as pure functions with tests for each variant; fail; implement; pass.
- [ ] Build the window and tray. Run with `--simulate` and temporary folders; screenshot, and post `WM_DPICHANGED` to the test window to check 150%; keyboard only: Tab reaches every control, Esc closes.
- [ ] Handle `TaskbarCreated`; check by restarting Explorer only if the owner agrees, otherwise post the registered message to the app window.
- [ ] e2e still passes. Record idle private memory with the window never opened and after closing it. Commit.

### Task 11: Parity, then remove the C#

**Files:** Create `tests/parity/{Parity.cs,parity.cpp,generate.py,run.ps1}`. Delete `src/Tapalight*`, `tests/Tapalight.Tests` after it passes (move `events.jsonl` to `tests/native/` and update the replay test's path).

- [ ] `generate.py` (fixed seed): 5,000 event sequences with times, using every event name, two tools, shared and missing ids; 200 settings files with nesting, odd numbers, non-ASCII, CRLF/LF, BOM, other hooks, old Tapalight entries.
- [ ] Both programs print the displayed status after every event, and the bytes of each settings file after connect and after disconnect. `run.ps1` diffs them.
- [ ] Run; investigate every difference. The only accepted one: the user's own characters written unescaped instead of `\u`. Fix until clean; record the counts in the commit message.
- [ ] Delete the C#. `build.ps1 -TestsOnly` and e2e pass. Commit.

### Task 12: Installer, release checks, documents

**Files:** Modify `installer/Tapalight.iss`, `build.ps1`, `README.md`, `THIRD-PARTY-NOTICES.txt`.

- [ ] `build.ps1`: build app and hook with the flags above and `app.rc` through `windres`; ship LICENSE, notices, LLVM and mingw-w64 licence texts; drop every .NET step; keep the local-path guard; fail if a target size is exceeded.
- [ ] Installer 0.2.0: `[InstallDelete]` for each entry of `removed-in-0.2.txt`; uninstall also removes `lighting2.json`, `looks.json`, `config.json`, `config.damaged.json`, keeping the lighting and looks files if the restore failed.
- [ ] Trial install, upgrade and uninstall. These cannot be isolated: the installer uses the real uninstall entry, Start-menu shortcut, data folder and autostart value, and 0.1.0 shares the running app's names. Run them only with the owner's explicit yes:
  1. The owner quits their Tapalight; check that no Tapalight process is running.
  2. Back up `%LOCALAPPDATA%\Tapalight`, the `Run` value `Tapalight`, the uninstall key, the Start-menu shortcut and the install folder.
  3. Set `TAPALIGHT_DATA`, `CLAUDE_CONFIG_DIR`, `CODEX_HOME` and `TAPALIGHT_PORT` for every setup, uninstaller and app process, and pass `/DIR=<temporary folder>`.
  4. Fresh install; upgrade over `old\TapalightSetup.exe` running with `--simulate`; uninstall. Assert exit codes, no .NET files left, other hooks kept, no Tapalight processes.
  5. Restore the backups and confirm each one.
  Without the owner's yes, skip this step and report it as not run.
- [ ] README: settings window, sizes as measured, requirements, building without .NET, unsupported downgrade, what is unverified.
- [ ] Commit. Then ask the owner before installing on their PC, testing on the keypad, pushing or releasing.
