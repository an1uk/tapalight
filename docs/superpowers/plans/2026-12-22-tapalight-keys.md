# Keys and dial Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** The KB1's three keys and dial do actions chosen in Tapalight's settings window.

**Architecture:** The engine thread, which already owns the keypad, temporarily gives controls the keys F19 to F24 and puts the user's own back. A second thread ("hands") takes those keys with `RegisterHotKey` and runs the action bound to each. Actions are one file per kind and act only through an interface, so tests and `--simulate` copies record instead of doing.

**Tech Stack:** C++20, Win32, LLVM-MinGW, the test harness in `tests/native/check.h`, `tests/e2e.py`.

**Spec:** `docs/superpowers/specs/2026-12-22-tapalight-keys-design.md`

## Global Constraints

- No test, script or agent may touch the real keypad, press or send real keys, open real apps, or read or write the real `.claude`, `.codex` or `%LOCALAPPDATA%\Tapalight`. Run the built app only through `tests\e2e.py`. Never stop, start or replace the installed Tapalight that is running on this PC.
- No Save command (`0x0D`) anywhere. Every command byte that can reach the keypad is chosen in `src/core/packets.cpp`.
- No keyboard hook, raw input or key logging. Keys are taken with `RegisterHotKey` only.
- Nothing is assigned and no hotkey is taken until the user chooses an action. Default for every control: its own function.
- Nothing typed, dictated, opened or any session id is logged or stored (the user's chosen shortcut and target in `config.json` excepted).
- Own shipped files under 2 MB, installer under 4 MB, idle private memory under 5 MB, no new runtime dependency.
- Match the code around you: comment density, naming, `namespace tl`, 120 columns, plain British English in anything shown.
- Tests first and seen to fail. `powershell -NoProfile -File build.ps1 -TestsOnly` must end with 0 failures before each commit.
- Commit on branch `keys` only. Never push. End messages with `Co-Authored-By: Claude Opus 5.6 <noreply@anthropic.com>`.

- The neutral keys are F19 to F24 (USB `0x6E` to `0x73`, `VK_F19` to `VK_F24`), one for each control in the keypad's own order. Never F13 to F18: the owner says many keyboards have F13.

## Review Focus

- The keypad is unplugged while a key is held: held keys are let go, and nothing stays "down" in Windows.
- The app is killed while controls are assigned, then started again: the user's own records, not F19, are restored.
- The user already set F19 to F24 with the SayoDevice configurator: actions work, nothing is written, nothing "restored".
- Another program already has F19: that control reports a problem and the others keep working.
- A session id from UDP holding `&`, `/`, quotes or spaces never reaches a link.

---

### Task 1: Key packets and the keeper of the user's own assignments

**Files:** Modify `src/core/packets.{h,cpp}`, `src/core/port.h`, `src/app/hid_port.cpp`, `src/app/main.cpp` (`Pretend`), `tests/native/engine_tests.cpp` (`Wrapper`) and any other `LedPort`. Create `src/core/keypad_keys.{h,cpp}`. Test `tests/native/packet_tests.cpp`, `tests/native/keypad_keys_tests.cpp`.

**Interfaces (produces):**
```cpp
// packets.h
constexpr int kKeys = 6;
enum class Control { Right, Middle, Left, Press, TurnLeft, TurnRight };  // the keypad's own numbers, 0 to 5
Packet readKeyPacket(int key);   // command 0x10
Packet writeKeyPacket(int key, const Record &record, const Record &original);
Record neutral(int key, const Record &original);  // first layer: mode 1, values {0, 0x6E + key, 0, 0}
// port.h, added to LedPort (SimulatedPort gains `keys`, starting as the six records of the spec's table)
virtual Record readKey(int key) = 0;
virtual void writeKey(int key, const Record &record, const Record &original) = 0;
// keypad_keys.h
struct KeyWish { bool take = false; std::optional<uint8_t> media; };  // media: what the action sends, if a media key
using KeyWishes = std::array<KeyWish, kKeys>;
class KeypadKeys {
public:
    explicit KeypadKeys(std::filesystem::path folder);  // keeps keys.json there
    bool owed();                                        // our keys may be on the keypad; true if the file is unreadable
    // Gives the wished controls their neutral keys and every other one its own back.
    // Returns, as bits by control, those that now send their neutral key.
    unsigned apply(LedPort &port, const KeyWishes &wishes);
};
```
Layer 0 starts at byte 16: mode at 16, values at 20 to 23. Bytes 17 to 19 and everything else are copied from the original.

Rules for `apply`, mirroring `KeypadLights::apply` (reuse its file helpers; move shared ones out of `lighting.cpp` rather than copying):
- Read each record twice; differing reads throw `PortError`.
- With no assigned state on file, what the keypad holds is the user's own.
- A wish is satisfied without a write when the user's own record already equals `neutral(key, own)` (bit set), or when its first layer is mode 3 with value 0 equal to `media` (bit clear: the keypad does it by itself).
- `keys.json` (`{"Assigned": bool, "Records": [6 hex strings]}`) is written and flushed before the first write, and set to `Assigned: false` only once every restore has read back.
- A record that is neither the own nor the neutral one is left alone, its bit is clear, and it does not make `apply` throw.
- A damaged `keys.json`: controls holding their neutral key are not written; if any does, throw `Damaged` with "Your saved key assignments are damaged. Unplug the keypad, delete <path>, then plug it in again."; if none does, keep a copy of the file aside and start afresh.

- [ ] Write failing tests: exact 64 bytes of the write packet for the left key (`21 92 34 1f 3c 00 10 02` then the record, from the owner's keypad: own record `01000000e2046c070807080764000000` `030000000e000000` `03` + 31 zero bytes) and of the restore packet (`21 92 44 af 3c 00 10 02`); refusal of any other byte change, another control's F key, modifiers, layer 1, key 6 and key -1; each `apply` rule above; crash between the file and the first write; crash after two of three writes; replug (records back to own) then `apply` again; a write that does not read back throws and stays owed.
- [ ] See them fail, implement, see them pass, run the whole suite, commit.

### Task 2: Configuration and sessions

**Files:** Modify `src/core/config.{h,cpp}`, `src/core/status.{h,cpp}`. Test `config_tests.cpp`, `status_tests.cpp`.

**Interfaces (produces):**
```cpp
// config.h
struct Binding { std::string action = "own", value, value2; bool operator==(const Binding &) const = default; };
struct Dictation {  // shortcuts in the text form of Task 3
    std::string claude = "RightCtrl", codex = "Ctrl+Shift+D", terminal = "Space";
    std::string where = "attention";  // when no AI app is in front: attention, last, claude or codex
};
struct Keys { Binding left, middle, right, press, turn; Dictation dictation; };
struct Config { Looks looks; int clearMinutes = 2; Keys keys; };
Keys suggestedKeys();  // left ai-attention, middle ai-dictate, right ai-stop, press media-mute, turn volume
// status.h
struct SessionInfo { std::string tool, session; Status status; double seen; };
std::vector<SessionInfo> StatusBoard::sessions(double now) const;  // not Idle ones, most urgent first, then latest seen
void StatusBoard::clearFinished(double now);  // every Done or Failed session counts as seen
```
`config.json` gains `"Keys": {"Left": {"Action", "Value", "Value2"}, "Middle", "Right", "Press", "Turn", "Dictation": {"Claude", "Codex", "Terminal", "Where"}}`. Missing or wrongly typed members keep their defaults, one by one. Unknown action ids are kept in the file and act as `own`. Strings longer than 2,000 bytes read as absent. The Defaults button of the lights page must not reset `keys`.

- [ ] Failing tests: round trip with non-ASCII paths; a 0.2.0 file loads with every control `own`; each malformed member; `sessions` order, hidden helper forks absent; `clearFinished` leaves Running and Attention.
- [ ] Implement, suite passes, commit.

### Task 3: Shortcuts and actions

**Files:** Create `src/core/chord.{h,cpp}`, `src/actions/action.h`, `src/actions/{ai,keyboard,media,open,windows,none}.cpp`, `src/actions/all.cpp`. Modify `build.ps1` (add `src\actions` to both source lists). Test `chord_tests.cpp`, `action_tests.cpp`.

**Interfaces (produces):**
```cpp
// chord.h: a shortcut as virtual-key codes, modifiers first
struct Chord { std::vector<uint16_t> keys; bool operator==(const Chord &) const = default; };
std::optional<Chord> parseChord(std::string_view text);  // "Ctrl+Shift+D", "RightCtrl", "Space", "Win+Shift+S"
std::string chordText(const Chord &chord);               // the same form; parseChord(chordText(c)) == c
// action.h
enum class App { None, Claude, Codex, Terminal };
struct World {  // all an action can reach; the tests' and the simulated one only record
    virtual ~World() = default;
    virtual void down(const Chord &) = 0;
    virtual void up(const Chord &) = 0;     // releases in reverse order
    virtual void wheel(int notches, bool ctrl) = 0;
    virtual App front() = 0;
    virtual bool openLink(const std::string &uri) = 0;     // codex: and claude: links only
    virtual bool openTarget(const std::string &target) = 0;  // what the user chose: a file, folder, app or https/http page
    virtual bool bringForward(App app) = 0;
    virtual void lockPc() = 0;
    virtual std::vector<SessionInfo> sessions() = 0;
    virtual void togglePause() = 0;
    virtual void clearFinished() = 0;
};
enum class Kind { Key, Turn };
enum class Detail { None, Shortcut, TwoShortcuts, Target, Dictation };
struct Call { World &world; const Binding &binding; const Dictation &dictation; bool right; };  // right: dial direction
struct Action {
    std::string_view id; const wchar_t *name, *group; Kind kind; Detail detail;
    std::optional<uint8_t> media[2];       // keypad media codes: press or turn left, turn right
    void (*press)(const Call &);           // for a turn, once for each notch
    void (*release)(const Call &);         // nullptr if it has nothing to let go
    const wchar_t *warning = L"";
};
std::span<const Action *const> allActions();
const Action &findAction(std::string_view id, Kind kind);  // the "own" action if there is none
bool safeSessionId(std::string_view id);   // 1 to 128 of A-Z a-z 0-9 - _
```
Ids, keys: `own`, `none`, `ai-attention`, `ai-dictate`, `ai-stop`, `ai-claude`, `ai-codex`, `ai-new-codex`, `lights-pause`, `lights-clear`, `shortcut`, `copy`, `paste`, `undo`, `screenshot` (Win+Shift+S), `enter`, `open`, `media-play` (12), `media-next` (15), `media-previous` (14), `media-mute` (8), `win-lock`, `win-desktop` (Win+D), `win-dictation` (Win+H). Dial: `own`, `none`, `volume` (11, 10), `scroll`, `zoom` (wheel with Ctrl), `tabs` (Ctrl+Shift+Tab, Ctrl+Tab), `undo-redo` (Ctrl+Z, Ctrl+Y), `tracks` (14, 15), `sessions`, `shortcuts`. Add `ai-new-claude` only if a new-session link is found in Claude's documentation; otherwise leave it out and say so in the report.

- `ai-attention`: the first of `sessions()`, preferring Attention, then Done, then Failed, then Running. Codex: `codex://threads/<id>` if `safeSessionId`. Claude: `claude://code/needs-input` if Attention. If there is no link or it fails: `bringForward` that tool's app, then `Terminal`. No session: do nothing.
- `ai-stop`: Esc only if `front()` is not `None`.
- `enter` has the warning "Enter can approve something you have not read."
- `sessions` on the dial steps through `sessions()` in a stable order (tool, then id) and opens each as `ai-attention` would, without links for a Claude session that is not waiting: those bring Claude forward.
- `ai-dictate` is a small state machine, `class Dictating` in `ai.cpp`, fed by `press`, `release` and `tick(now)`: with an AI app in front, act at once; otherwise go to the app of `dictation.where` and wait up to 2 s for `front()` to become it, and begin only if the key is still held. Claude and Terminal: `down` then `up`. Codex: tap on press, tap on release. The release goes the way the press went. After 300 s it is released by itself. A Codex release tap is sent only if Codex is in front; otherwise when the same process next is, within 60 s and with no modifier held. It never sends Enter.

- [ ] Failing tests with a recording `World`: every action's exact calls; the dictation cases above including release before the app arrives, front changing while held, and the 300 s limit; unsafe session ids; `parseChord` refusals (empty, only `+`, unknown names, more than 5 keys, a modifier twice); ids unique; every `media` code matches the spec.
- [ ] Implement, suite passes, commit.

### Task 4: The engine assigns, the hands act

**Files:** Create `src/app/hands.{h,cpp}` (thread, hotkeys, bookkeeping), `src/app/world.{h,cpp}` (the real `World` and the simulated one). Modify `src/app/engine.{h,cpp}`, `src/app/main.cpp`, `build.ps1` (tests take `hands.cpp`, never `world.cpp`). Test `engine_tests.cpp`, `hands_tests.cpp`.

**Interfaces (produces):**
```cpp
// engine.h, in Snapshot
unsigned keysTaken = 0;                    // bits by control
std::optional<std::string> keysProblem;
std::vector<SessionInfo> sessions;
void Engine::clearFinished();
void Engine::deviceChanged();              // look at the keypad soon
// hands.h
struct Grabber {  // the hotkeys, so that tests need none
    virtual ~Grabber() = default;
    virtual bool grab(int key) = 0;        // false if another program has it
    virtual void letGo(int key) = 0;
    virtual bool held(int key) = 0;
};
class Bindings {   // the logic, on one thread, with no windows: tested directly
public:
    Bindings(World &world, Grabber &grabber);
    void set(const Keys &keys, unsigned taken);   // lets go of what is held first if a binding changes
    void pressed(int key, double now);
    void tick(double now);                        // finds releases; ends what has run too long
    void releaseAll();
    bool busy() const;                            // something is held or waiting
    std::optional<std::string> problem() const;   // names the controls another program holds
    void setObserver(std::function<void(int key)> seen);  // while set, presses are shown and not acted on
};
class Hands;       // the thread: a message-only window of class "Tapalight.Keys", WM_HOTKEY with id = key
```
- The engine keeps a second connection for the keys, made with the same `Connect`, and applies `KeyWishes` from the configuration after each change, on `deviceChanged`, and every 30 s while any wish is set. With no wish and nothing `owed()`, it opens nothing.
- Restores in `sleep`, `endingSession`, `stop`; assigns again after `wake` and the quiet time. `stop()` is true only if lights and keys are both restored. A failure of one never stops the other from being restored. All inside the existing 8 s limit.
- `--quit` with no app running restores the keys too. `main.cpp` hands `WM_DEVICECHANGE` (`DBT_DEVNODES_CHANGED`) to `deviceChanged()`.
- Pausing the lights leaves the keys alone.
- The thread takes F19 + key (`VK_F19` + control) for the bits of `keysTaken` that have an action, with `MOD_NOREPEAT` and each of the 16 combinations of modifiers. Only the bare one failing counts as "another program has it".
- `held` asks `GetAsyncKeyState` for that one key, polled every 15 ms only while `busy()`; otherwise the thread sleeps in `GetMessage`.
- `releaseAll` runs when the bits change, when the keypad goes, on sleep, sign-out and stop, and before the thread ends.
- The real `World`: `SendInput` with scan codes, extended keys flagged; `front()` by the front window's program name: `claude.exe`; `chatgpt.exe` or `codex.exe`; `windowsterminal.exe`, `conhost.exe`, `powershell.exe`, `pwsh.exe`, `cmd.exe`, `wezterm-gui.exe`, `alacritty.exe`. `bringForward` finds that program's visible top-level window, restores it if minimised, and otherwise starts the app through `shell:AppsFolder` only for `ai-claude` and `ai-codex`. `openTarget` uses `ShellExecuteEx` without a shell command line; a refusal becomes a problem text without the target's name.
- `--simulate`: the simulated `World` appends one line for each call to `actions.txt` in the data folder and `front()` is what `front.txt` there says (`claude`, `codex`, `terminal`, else none); its `Grabber` grabs nothing and `held` is whether `held.txt` exists.

- [ ] Failing tests: engine assigns, restores on each of the four occasions, recovers after a kill (a second engine on the same folder), opens nothing by default, lights restored though keys fail and the reverse; `Bindings`: a taken key elsewhere, release found by `tick`, `releaseAll` in each case, observer mode does nothing, a changed binding while held lets go of the old one.
- [ ] Implement, suite passes, full app builds, e2e passes unchanged, commit.

### Task 5: The "Keys and dial" page

**Files:** Modify `src/app/window.{h,cpp}`, `src/app/app.rc`, `src/app/resource.h`, `src/app/labels.{h,cpp}`, `src/app/tray.cpp` if needed. Create `src/app/keys_page.{h,cpp}`, `src/app/binding_dialog.{h,cpp}`. Test `labels_tests.cpp`, `tests/e2e.py`.

- A tab control with "Status lights" (today's contents, unchanged control ids) and "Keys and dial". The keypad line, status, problem box, Start with Windows and Close stay visible on both.
- Five rows as drawn in the spec: a drop-down of `allActions()` of the right kind, listed under their groups, and a `...` button enabled when the action has a `Detail`. Choosing one that needs a detail opens it at once; cancelling puts the old choice back.
- Detail dialogs: record a shortcut (a box that shows what is pressed, with Tab and Esc reachable by typing the shortcut's name instead); a file or folder picked with the standard dialog, or an address typed (only `http` and `https`); the three dictation shortcuts and where to go, with the text: "Claude: turn on "Dictate anywhere" in Claude's desktop settings. Codex: do not give its system-wide dictation the same key as Claude's."
- "Use suggested layout" sets `suggestedKeys()` and keeps the dictation settings. "Bring back my own keys" sets every control to `own`. Both apply at once.
- Text on the page: "Changes are temporary: quitting Tapalight brings your own keys back. Quit Tapalight before using a keypad configurator. F19 to F24 are taken from every keyboard while in use."
- A row is highlighted for a moment when its control is used, and no action is done while this page is in front (observer mode). For a control that is `own` there is nothing to see; the page says "Press a key that has an action to find it in this list."
- `keysProblem` and `Bindings::problem()` are shown in the problem box and the tray tooltip.
- Works from the keyboard, names every control for screen readers, scales on a display change.

- [ ] Failing e2e checks first: the page opens, the suggested layout is stored and its keys taken, a posted `WM_HOTKEY` is not acted on while the page is in front and is once it closes (seen in `actions.txt`), "Bring back my own keys" restores, the lights page still passes every old check.
- [ ] Implement, suite and e2e pass, commit.

### Task 6: End to end, upgrade and words

**Files:** Modify `tests/e2e.py`, `README.md`, `installer/Tapalight.iss`, `src/app/app.rc` or wherever the version stands, `THIRD-PARTY-NOTICES.txt`.

- e2e: dictation held and released with `front.txt` and `held.txt`; suspend while held; sign-out; kill while assigned, start again, `--quit`: `keys.json` says `Assigned: false`; a 0.2.0 data folder starts with nothing assigned.
- Installer: version 0.3.0; uninstall removes `keys.json` under the same rule as the lighting files.
- README: what the keys can do, the suggested layout, dictation set-up for each app, the SayoDevice fallback with its table (Right F19, Middle F20, Left F21, Press F22, Turn left F23, Turn right F24), that nothing is saved to the keypad, and an honest list of what has not been checked on hardware.
- Credit github.com/paulboony/fiio-kb1k-config (MIT) for the key record layout.

- [ ] e2e checks fail first where they test new behaviour, then pass; full `build.ps1` passes its size limits; commit.
