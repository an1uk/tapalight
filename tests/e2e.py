"""The real app with a pretend keypad, driven through the real hook: python -I tests/e2e.py build/Tapalight.exe

Safe beside an installed, running Tapalight. Every start of the program goes through App.command(), which
refuses to run it without --simulate and temporary folders, and nothing that reaches the control pipe is
sent until the test copy has been seen to serve a pipe of its own.
"""
import ctypes
import json
import os
import re
import socket
import subprocess
import sys
import tempfile
import threading
import time
from ctypes import wintypes

PORT = 47693  # never 47652, the installed app's
RUNNING, ATTENTION, DONE = (0x00, "0000FF"), (0x02, "FF8000"), (0x00, "00FF00")


def fail(why):
    raise SystemExit("e2e FAILED: " + why)


def check(holds, what):
    if not holds:
        fail(what)
    print("ok  " + what)


def within(seconds, holds):
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        if holds():
            return True
        time.sleep(0.02)
    return holds()


def pipes():
    """The Tapalight pipes there are now. Listing them sends nothing to anyone."""
    return {name for name in os.listdir("\\\\.\\pipe\\") if name.startswith("Tapalight-")}


kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
kernel32.CreateMutexW.restype = kernel32.CreateNamedPipeW.restype = wintypes.HANDLE
kernel32.CreateMutexW.argtypes = [wintypes.LPVOID, wintypes.BOOL, wintypes.LPCWSTR]
kernel32.CreateNamedPipeW.argtypes = [wintypes.LPCWSTR] + [wintypes.DWORD] * 6 + [wintypes.LPVOID]
kernel32.ConnectNamedPipe.argtypes = [wintypes.HANDLE, wintypes.LPVOID]
kernel32.ReadFile.argtypes = kernel32.WriteFile.argtypes = [
    wintypes.HANDLE, wintypes.LPVOID, wintypes.DWORD, ctypes.POINTER(wintypes.DWORD), wintypes.LPVOID]
kernel32.FlushFileBuffers.argtypes = kernel32.CloseHandle.argtypes = [wintypes.HANDLE]


def impostor(pipe, reply):
    """Answers one asker on the test copy's pipe name, as an app that never ends would."""
    server = kernel32.CreateNamedPipeW("\\\\.\\pipe\\" + pipe, 3, 0, 1, 256, 256, 0, None)
    if server == wintypes.HANDLE(-1).value:
        fail("the pretended pipe could not be made")

    def serve():
        kernel32.ConnectNamedPipe(server, None)
        buffer, count = ctypes.create_string_buffer(64), wintypes.DWORD()
        kernel32.ReadFile(server, buffer, 64, ctypes.byref(count), None)
        kernel32.WriteFile(server, reply, len(reply), ctypes.byref(count), None)
        kernel32.FlushFileBuffers(server)
        kernel32.CloseHandle(server)

    threading.Thread(target=serve, daemon=True).start()


class App:
    def __init__(self, exe, root):
        self.exe = os.path.abspath(exe)
        self.hook = os.path.join(os.path.dirname(self.exe), "tapalight-hook.exe")
        self.root = os.path.realpath(root)
        self.data, self.claude, self.codex = (os.path.join(self.root, n) for n in ("data", "claude", "codex"))
        os.mkdir(self.claude)
        os.mkdir(self.codex)
        self.env = dict(os.environ, TAPALIGHT_DATA=self.data, CLAUDE_CONFIG_DIR=self.claude,
                        CODEX_HOME=self.codex, TAPALIGHT_PORT=str(PORT))

    def command(self, *options):
        temporary = os.path.realpath(tempfile.gettempdir()) + os.sep
        for name in ("TAPALIGHT_DATA", "CLAUDE_CONFIG_DIR", "CODEX_HOME"):
            if not os.path.realpath(self.env.get(name) or ".").startswith(temporary):
                fail("refusing to start the app: %s is not a temporary folder" % name)
        if self.env.get("TAPALIGHT_PORT") != str(PORT) or PORT == 47652:
            fail("refusing to start the app: TAPALIGHT_PORT is not the test's")
        return [self.exe, "--simulate", "--port", str(PORT), *options]

    def start(self):
        return subprocess.Popen(self.command(), env=self.env)

    def run(self, *options):
        try:
            return subprocess.run(self.command(*options), env=self.env, timeout=30).returncode
        except subprocess.TimeoutExpired:
            fail("%s did not end" % " ".join(options or ["a second copy"]))

    def send(self, event, **fields):
        message = dict(hook_event_name=event, session_id="e2e", **fields)
        subprocess.run([self.hook, "claude"], input=json.dumps(message).encode(), env=self.env,
                       timeout=10, check=True)

    def lighting(self):
        try:
            with open(os.path.join(self.data, "lighting2.json"), "rb") as f:
                return json.load(f)
        except (OSError, ValueError):  # not there yet, or being replaced
            return None

    def painted(self):
        state = self.lighting()
        return None if state is None else state["Painted"]

    def wrote(self, look):
        """Whether that colour has been written to the first key since the last restore."""
        state = self.lighting() or {}
        records = [bytes.fromhex(r) for r in (state.get("Written") or [[]])[0]]
        return any(r[0x10] == look[0] and r[0x14:0x17].hex().upper() == look[1] for r in records)

    def write(self, name, text):
        with open(os.path.join(self.data, name), "w", encoding="utf-8") as f:
            f.write(text)

    def keys(self):
        try:
            with open(os.path.join(self.data, "keys.json"), encoding="utf-8") as f:
                return json.load(f)
        except (OSError, ValueError):  # not there yet, or being replaced
            return {}

    def assigned(self):
        """Whether keys are said to be lent; None if they never were."""
        return self.keys().get("Assigned")

    def done(self):
        """What the pressed keys would have done."""
        try:
            with open(os.path.join(self.data, "actions.txt"), encoding="utf-8") as f:
                return f.read().split("\n")[:-1]
        except OSError:
            return []


# The settings window, driven only by messages to the test copy's own windows, found by its process id.
user32 = ctypes.WinDLL("user32", use_last_error=True)
user32.SendMessageW.restype = ctypes.c_ssize_t
user32.SendMessageW.argtypes = [wintypes.HWND, wintypes.UINT, ctypes.c_size_t, ctypes.c_ssize_t]
user32.PostMessageW.argtypes = [wintypes.HWND, wintypes.UINT, ctypes.c_size_t, ctypes.c_ssize_t]
user32.GetDlgItem.restype = wintypes.HWND
user32.FindWindowExW.restype = wintypes.HWND
user32.FindWindowExW.argtypes = [wintypes.HWND, wintypes.HWND, wintypes.LPCWSTR, wintypes.LPCWSTR]
WM_QUERYENDSESSION, WM_POWERBROADCAST, SUSPEND, RESUME = 0x11, 0x218, 0x4, 0x12
WM_HOTKEY, WM_DEVICECHANGE, DEVNODES_CHANGED = 0x312, 0x219, 0x7
RIGHT, MIDDLE, LEFT = 0, 1, 2  # the keypad's own numbers
user32.GetDlgItem.argtypes = [wintypes.HWND, ctypes.c_int]
user32.IsWindowVisible.argtypes = user32.IsWindowEnabled.argtypes = [wintypes.HWND]
WM_SETTEXT, WM_GETTEXT, WM_CLOSE, BM_CLICK, TRAY = 0x0C, 0x0D, 0x10, 0xF5, 0x8000 + 10
STATUS, MINUTES, PROBLEM, DEFAULTS, PULSE, CLAUDE_TEXT, CLAUDE_BUTTON, CODEX_BUTTON = \
    102, 106, 109, 108, 140, 201, 202, 206
STARTUP, TABS, KEY_ACTION, KEY_MORE, KEY_HINT, KEY_WARNING, SUGGESTED, OWN_KEYS = \
    110, 111, 165, 170, 175, 176, 178, 179
SHORTCUT, TARGET, WHERE, DETAIL_PROBLEM, TOOL_CHOICE, IDOK, IDCANCEL = 300, 311, 314, 315, 317, 1, 2
WM_ACTIVATE, WM_ACTIVATEAPP, WM_KEYDOWN, WM_COMMAND = 0x06, 0x1C, 0x100, 0x111
TCM_GETITEMCOUNT, TCM_SETCURFOCUS = 0x1304, 0x1330
CB_GETCOUNT, CB_GETCURSEL, CB_SETCURSEL, CB_SHOWDROPDOWN, CB_FINDSTRINGEXACT, CBN_SELCHANGE = \
    0x146, 0x147, 0x14E, 0x14F, 0x158, 1


def windows(pid, name):
    found = []

    @ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)
    def each(window, _):
        owner, kind = wintypes.DWORD(), ctypes.create_unicode_buffer(64)
        user32.GetWindowThreadProcessId(window, ctypes.byref(owner))
        user32.GetClassNameW(window, kind, 64)
        if owner.value == pid and kind.value == name:
            found.append(window)
        return True

    user32.EnumWindows(each, 0)
    return found


class Window:
    def __init__(self, process):
        self.pid = process.pid
        check(within(10, lambda: windows(self.pid, "Tapalight.Events")), "a copy for the window runs")
        time.sleep(0.5)

    def dialogs(self):
        """The settings window (it has the status line) and any message box."""
        found = [w for w in windows(self.pid, "#32770") if user32.IsWindowVisible(w)]
        ours = [w for w in found if user32.GetDlgItem(w, STATUS)]
        return ours, [w for w in found if w not in ours]

    def open(self):
        user32.PostMessageW(windows(self.pid, "Tapalight.Events")[0], TRAY, 0, 0x203 | 1 << 16)  # double-click
        check(within(5, lambda: self.dialogs()[0]), "the settings window opens")
        self.dialog = self.dialogs()[0][0]
        time.sleep(0.3)

    def close(self):
        user32.PostMessageW(self.dialog, WM_CLOSE, 0, 0)
        check(within(5, lambda: not self.dialogs()[0]), "the settings window closes")

    def item(self, ident):
        return user32.GetDlgItem(self.dialog, ident)

    def text(self, ident):
        buffer = ctypes.create_unicode_buffer(8192)
        user32.SendMessageW(self.item(ident), WM_GETTEXT, 8192, ctypes.addressof(buffer))
        return buffer.value

    def type(self, ident, text):
        buffer = ctypes.create_unicode_buffer(text)
        user32.SendMessageW(self.item(ident), WM_SETTEXT, 0, ctypes.addressof(buffer))

    def click(self, ident):
        user32.PostMessageW(self.item(ident), BM_CLICK, 0, 0)


def config_of(app):
    try:
        with open(os.path.join(app.data, "config.json"), encoding="utf-8") as f:
            return json.load(f)
    except (OSError, ValueError):
        return {}


def minutes(app):
    return config_of(app).get("ClearMinutes")


def window_tests(app, started):
    # An action that no version knows, so nothing is done with it.
    chosen = {"Action": "e2e-unknown", "Value": "kept", "Value2": ""}
    os.mkdir(app.data)
    with open(os.path.join(app.data, "config.json"), "w", encoding="utf-8") as f:
        json.dump({"Keys": {"Left": chosen}}, f)
    process = app.start()
    started.append(process)
    window = Window(process)
    window.open()

    # A message box runs a loop of its own; the window must still be kept up to date afterwards.
    app.send("UserPromptSubmit")
    check(within(5, lambda: window.text(STATUS) == "Status: Working"), "the window shows Working")
    window.click(CLAUDE_BUTTON)
    check(within(5, lambda: window.dialogs()[1]), "connecting shows the note")
    time.sleep(2.5)
    user32.PostMessageW(window.dialogs()[1][0], WM_CLOSE, 0, 0)
    check(within(5, lambda: not window.dialogs()[1]), "the note closes")
    app.send("Stop")
    check(within(5, lambda: window.text(STATUS) == "Status: Finished"),
          "after a note that stayed up, the window still follows: Finished")

    # Typed minutes are stored after a pause, not at each key, and on closing.
    window.type(MINUTES, "1")
    time.sleep(0.2)
    window.type(MINUTES, "15")
    time.sleep(0.2)
    check(minutes(app) is None, "minutes are not stored while they are being typed")
    check(within(3, lambda: minutes(app) == 15), "and are stored after a pause")
    window.type(MINUTES, "7")
    window.close()
    check(within(3, lambda: minutes(app) == 7), "closing stores what was just typed")

    # The Defaults button is about the lights: what the user chose for the keys stays.
    window.open()
    window.click(DEFAULTS)
    check(within(3, lambda: minutes(app) == 2), "Defaults brings the lights' own settings back")
    check(config_of(app)["Keys"]["Left"] == chosen, "and leaves the keys as the user set them")
    window.close()

    # What the user just tried and could not do is shown until the window closes.
    config = os.path.join(app.data, "config.json")
    os.remove(config)
    os.mkdir(config)  # it cannot be written over now
    window.open()
    window.click(PULSE)
    check(within(8, lambda: "could not be saved" in window.text(PROBLEM)), "a setting that cannot be saved is reported")
    window.close()
    window.open()
    check("could not be saved" not in window.text(PROBLEM), "and the report is gone once the window was closed")
    window.close()
    os.rmdir(config)

    # Every tool's problem can be read in full, named.
    for folder, name in ((app.claude, "settings.json"), (app.codex, "hooks.json")):
        with open(os.path.join(folder, name), "w", encoding="utf-8") as f:
            f.write("not json tapalight-hook")
    window.open()
    shown = window.text(PROBLEM)
    check("Claude Code: " in shown and "Codex: " in shown and shown.count("strict JSON") == 2
          and "settings.json" in shown and "hooks.json" in shown, "both tools' problems are listed, each named")
    window.click(CODEX_BUTTON)
    time.sleep(0.5)
    check(window.text(PROBLEM).count("hooks.json") == 1 and not window.dialogs()[1],
          "a connect that fails lists the same problem once")
    window.close()
    check(app.run("--quit") == 0 and process.wait(10) == 0, "--quit ends the copy used for the window")


def power_tests(app, started):
    """Sleep, wake and sign-out, as Windows would say them, to the test copy's own hidden window only."""
    process = app.start()
    started.append(process)
    check(within(10, lambda: windows(process.pid, "Tapalight.Events")), "a copy for sleep and sign-out runs")
    events = windows(process.pid, "Tapalight.Events")[0]
    time.sleep(0.5)
    app.send("UserPromptSubmit")
    check(within(5, lambda: app.painted() is True), "painted before sleep")
    user32.SendMessageW(events, WM_POWERBROADCAST, SUSPEND, 0)  # returns once the app has handled it
    check(app.painted() is False, "suspend restores the lighting before it returns")
    app.send("PermissionRequest", tool_name="Bash")
    time.sleep(1.5)
    check(app.painted() is False, "and nothing is painted while asleep")
    user32.SendMessageW(events, WM_POWERBROADCAST, RESUME, 0)
    check(within(5, lambda: app.painted() is True), "resume paints again")
    user32.SendMessageW(events, WM_QUERYENDSESSION, 0, 0)
    check(app.painted() is False, "sign-out restores the lighting before it returns")
    app.send("UserPromptSubmit")
    time.sleep(1.5)
    check(app.painted() is False, "and stays quiet afterwards")
    check(app.run("--quit") == 0 and process.wait(10) == 0, "--quit ends the copy used for sleep and sign-out")


def keys_window(pid):
    """The test copy's window for the keys. No real hotkey reports to it, as it runs with --simulate."""
    window = None
    while True:
        window = user32.FindWindowExW(wintypes.HWND(-3), window, "Tapalight.Keys", None)  # HWND_MESSAGE
        if not window:
            return None
        owner = wintypes.DWORD()
        user32.GetWindowThreadProcessId(wintypes.HWND(window), ctypes.byref(owner))
        if owner.value == pid:
            return window


def press(process, key):
    """Says that a key of the keypad was pressed. Returns once the test copy has handled it."""
    user32.SendMessageW(keys_window(process.pid), WM_HOTKEY, key, 0)


def keys_tests(app, started):
    """Keys that are said to be pressed, by messages to the test copy only. What it would do is in actions.txt."""
    write, assigned, done = app.write, app.assigned, app.done
    os.mkdir(app.data)
    write("config.json", json.dumps({"Keys": {"Left": {"Action": "copy"}, "Middle": {"Action": "ai-dictate"},
                                              "Right": {"Action": "ai-stop"}}}))
    write("front.txt", "claude")
    process = app.start()
    started.append(process)
    check(within(10, lambda: assigned() is True and keys_window(process.pid)), "chosen actions lend keys")
    events = windows(process.pid, "Tapalight.Events")[0]
    check(within(5, lambda: press(process, LEFT) or done()), "a pressed key does its action")
    check(done()[:2] == ["down Ctrl+C", "up Ctrl+C"], "which is the one chosen")
    user32.SendMessageW(events, WM_DEVICECHANGE, DEVNODES_CHANGED, 0)

    held = os.path.join(app.data, "held.txt")
    write("held.txt", "")
    before = len(done())
    press(process, MIDDLE)
    time.sleep(0.5)
    check(done()[before:] == ["down RightCtrl"], "dictation holds its key while the keypad's is held")
    os.remove(held)
    check(within(2, lambda: done()[before:] == ["down RightCtrl", "up RightCtrl"]), "and lets go with it")

    write("held.txt", "")
    before = len(done())
    press(process, MIDDLE)
    user32.SendMessageW(events, WM_POWERBROADCAST, SUSPEND, 0)
    check(done()[before:] == ["down RightCtrl", "up RightCtrl"] and assigned() is False,
          "suspend lets go and gives the keys back before it returns")
    user32.SendMessageW(events, WM_POWERBROADCAST, RESUME, 0)
    check(within(5, lambda: assigned() is True), "resume lends them again")
    time.sleep(0.5)
    before = len(done())
    press(process, MIDDLE)
    check(app.run("--quit") == 0 and process.wait(10) == 0, "--quit while a key is held ends the app")
    check(done()[before:] == ["down RightCtrl", "up RightCtrl"] and assigned() is False,
          "and lets go and gives the keys back")

    killed = app.start()
    started.append(killed)
    check(within(10, lambda: assigned() is True), "keys lent by another copy")
    killed.kill()
    killed.wait(10)
    check(app.run("--quit") == 0 and assigned() is False, "--quit gives them back after a copy that was killed")


def dictation_tests(app, started):
    """Dictation in each app, and the ways it can be cut short: sign-out, and a copy that is killed."""
    done, held = app.done, os.path.join(app.data, "held.txt")

    def hold(front):
        """Presses the middle key with that app in front. Returns how much had been done before."""
        app.write("front.txt", front)
        app.write("held.txt", "")
        before = len(done())
        press(process, MIDDLE)
        return before

    os.mkdir(app.data)
    app.write("config.json", json.dumps({"Keys": {"Left": {"Action": "ai-attention"}, "Middle": {"Action": "ai-dictate"},
                                                  "Dictation": {"Where": "claude"}}}))
    process = app.start()
    started.append(process)
    check(within(10, lambda: app.assigned() is True and keys_window(process.pid)), "a copy for dictation lends its key")
    check(within(5, lambda: hold("claude") < len(done())), "and does its action")
    os.remove(held)
    check(within(2, lambda: done()[-1] == "up RightCtrl"), "and lets go")

    thread = "0199a213-81c0-7800-8aa1-bbab2a035a53"
    asks = dict(hook_event_name="PermissionRequest", session_id=thread, tool_name="Bash")
    subprocess.run([app.hook, "codex"], input=json.dumps(asks).encode(), env=app.env, timeout=10, check=True)
    check(within(5, lambda: press(process, LEFT) or done()[-1] == "link codex://threads/" + thread),
          "a Codex session that asks is opened by its whole id")

    tap = ["down Ctrl+Shift+D", "up Ctrl+Shift+D"]
    before = hold("codex")
    time.sleep(0.3)
    check(done()[before:] == tap, "Codex: one tap starts dictation")
    os.remove(held)
    check(within(2, lambda: done()[before:] == tap * 2), "and another ends it when the key is let go")

    before = hold("terminal")
    time.sleep(0.5)
    said = done()[before:]
    check(len(said) > 1 and set(said) == {"down Space"}, "a terminal: Space is held, with a keyboard's repeats")
    os.remove(held)
    check(within(2, lambda: done()[-1] == "up Space"), "and let go")
    time.sleep(0.2)
    check(done()[before:].count("up Space") == 1 and done()[-1] == "up Space", "once, with no repeat after it")

    before = hold("")
    time.sleep(0.3)
    check(done()[before:] == ["forward claude"], "no AI app in front: the chosen one is brought there first")
    app.write("front.txt", "claude")
    check(within(1.5, lambda: done()[before:] == ["forward claude", "down RightCtrl"]), "and then dictated to")
    app.write("front.txt", "codex")
    time.sleep(0.2)
    os.remove(held)
    check(within(2, lambda: done()[before + 2:] == ["up RightCtrl"]), "the release goes where the press went")

    before = hold("codex")
    app.write("front.txt", "")
    os.remove(held)
    time.sleep(0.6)
    check(done()[before:] == tap, "Codex left while the key is held: nothing is sent to another app")
    app.write("front.txt", "codex")
    check(within(2, lambda: done()[before:] == tap * 2), "and it is stopped once it is in front again")

    before = hold("")
    os.remove(held)
    time.sleep(0.3)
    app.write("front.txt", "claude")
    time.sleep(0.5)
    check(done()[before:] == ["forward claude"], "a key let go before the app is there dictates nothing")

    before = hold("claude")
    user32.SendMessageW(windows(process.pid, "Tapalight.Events")[0], WM_QUERYENDSESSION, 0, 0)
    check(done()[before:] == ["down RightCtrl", "up RightCtrl"] and app.assigned() is False,
          "sign-out gives the keys back before it returns, and lets go of the held one")
    press(process, MIDDLE)
    time.sleep(1.5)
    check(len(done()) == before + 2 and app.assigned() is False, "and nothing is lent or done afterwards")
    os.remove(held)
    check(app.run("--quit") == 0 and process.wait(10) == 0, "--quit ends the copy used for dictation")

    # Its own first layer for each control: media keys, in the keypad's own order. Never the lent F19 to F24.
    def own(state):
        records = [bytes.fromhex(r) for r in state.get("Records", [])]
        return [(r[0x10], r[0x14]) for r in records] == [(3, code) for code in (15, 12, 14, 8, 11, 10)]

    killed = app.start()
    started.append(killed)
    check(within(10, lambda: app.assigned() is True), "keys lent again")
    lent = app.keys()
    check(own(lent), "what is kept on disk is the user's own")
    killed.kill()
    killed.wait(10)
    check(app.keys() == lent, "a copy that is killed leaves them lent")
    again = app.start()
    started.append(again)
    check(within(10, lambda: keys_window(again.pid)), "another copy starts")
    check(within(5, lambda: press(again, MIDDLE) or len(done()) > before + 2), "and takes them over")
    check(app.keys() == lent, "and still knows the user's own")
    check(app.run("--quit") == 0 and again.wait(10) == 0, "--quit ends it")
    check(app.assigned() is False and own(app.keys()), "and the user's own keys are back")


def upgrade_tests(app, started):
    """The data folder that 0.2.0 left: its lights are kept, and no key is lent until the user chooses an action."""
    look = {"Colour": "123456", "Pulse": False}
    old = {"ClearMinutes": 5, "Looks": {name: look for name in ("Running", "Attention", "Done", "Failed")}}
    os.mkdir(app.data)
    app.write("config.json", json.dumps(old, indent=2))
    process = app.start()
    started.append(process)
    window = Window(process)
    app.send("UserPromptSubmit")
    check(within(5, lambda: app.painted() is True and app.wrote((0x00, "123456"))), "0.2.0's colours are used")
    for key in range(6):
        press(process, key)
    user32.SendMessageW(windows(process.pid, "Tapalight.Events")[0], WM_DEVICECHANGE, DEVNODES_CHANGED, 0)
    time.sleep(1)
    window.open()
    check(window.text(MINUTES) == "5", "and its minutes")
    check(all(window.text(KEY_ACTION + row) == "Keep its own function" for row in range(5)),
          "every control keeps its own function")
    window.close()
    check(not os.path.exists(os.path.join(app.data, "keys.json")) and app.done() == [],
          "no key is lent and none does anything")
    check(config_of(app) == old, "and the settings file is as it was")
    check(app.run("--quit") == 0 and process.wait(10) == 0, "--quit ends the copy used for the upgrade")
    check(not os.path.exists(os.path.join(app.data, "keys.json")), "still with nothing about keys on disk")


def upgrade_from_0_3_tests(app, started):
    """What 0.3.0 stored for the keys still does the same, and is stored in today's way with the next change."""
    os.mkdir(app.data)
    app.write("config.json", json.dumps({"Keys": {
        "Left": {"Action": "ai-codex", "Value": "", "Value2": ""},
        "Middle": {"Action": "ai-dictate", "Value": "", "Value2": ""},
        "Right": {"Action": "ai-new-claude", "Value": "", "Value2": ""},
        "Dictation": {"Claude": "F9", "Codex": "Ctrl+Shift+D", "Terminal": "Ctrl+Space", "Where": "codex"}}}))
    process = app.start()
    started.append(process)
    window = Window(process)
    check(within(10, lambda: app.assigned() is True and keys_window(process.pid)), "0.3.0's actions lend their keys")
    check(within(5, lambda: press(process, LEFT) or app.done()), "one of them does something")
    check(app.done()[0] == "forward codex", "which is to open the same app")
    press(process, RIGHT)
    check(app.done()[-1] == "link claude://code/new", "and a new session is one of the same tool")
    for front, keys in (("claude", "F9"), ("terminal", "Ctrl+Space")):
        app.write("front.txt", front)
        press(process, MIDDLE)
        check(within(2, lambda: app.done()[-1] == "up " + keys), "dictation in %s keeps its shortcut" % front)
    window.open()
    window.click(PULSE)
    check(within(5, lambda: "Apps" in config_of(app)["Keys"]["Dictation"]), "a change stores the settings anew")
    keys = config_of(app)["Keys"]
    check([(keys[row]["Action"], keys[row]["Value"]) for row in ("Left", "Middle", "Right")] ==
          [("ai-open", "codex"), ("ai-dictate", ""), ("ai-new", "claude")], "with the same actions")
    check(keys["Dictation"] == {"Apps": {"claude": "F9"}, "Terminals": {"claude": "Ctrl+Space"}, "Where": "codex"},
          "and the same dictation")
    window.close()
    check(app.run("--quit") == 0 and process.wait(10) == 0, "--quit ends the copy used for 0.3.0's settings")


def page_tests(app, started):
    """The "Keys and dial" page and its dialogs. Keys and focus are only said to be, by messages to the test copy."""
    assigned, done = app.assigned, app.done

    def shows(ident):
        return bool(user32.IsWindowVisible(window.item(ident)))

    def turn_to(page):
        user32.SendMessageW(window.item(TABS), TCM_SETCURFOCUS, page, 0)

    def chosen(row):
        return config_of(app)["Keys"][row]

    def selected(row):
        return user32.SendMessageW(window.item(KEY_ACTION + row), CB_GETCURSEL, 0, 0)

    def choose(row, name):
        box, text = window.item(KEY_ACTION + row), ctypes.create_unicode_buffer(name)
        index = user32.SendMessageW(box, CB_FINDSTRINGEXACT, ctypes.c_size_t(-1).value, ctypes.addressof(text))
        if index < 0:
            fail("there is no action called " + name)
        user32.SendMessageW(box, CB_SETCURSEL, index, 0)
        user32.PostMessageW(window.dialog, WM_COMMAND, CBN_SELCHANGE << 16 | KEY_ACTION + row, box)
        return index

    def details(what):
        check(within(5, lambda: window.dialogs()[1]), what)
        time.sleep(0.2)
        return window.dialogs()[1][0]

    def put(dialog, ident, text):
        buffer = ctypes.create_unicode_buffer(text)
        user32.SendMessageW(user32.GetDlgItem(dialog, ident), WM_SETTEXT, 0, ctypes.addressof(buffer))

    def read(dialog, ident):
        buffer = ctypes.create_unicode_buffer(1024)
        user32.SendMessageW(user32.GetDlgItem(dialog, ident), WM_GETTEXT, 1024, ctypes.addressof(buffer))
        return buffer.value

    def push(dialog, ident):
        user32.PostMessageW(user32.GetDlgItem(dialog, ident), BM_CLICK, 0, 0)

    def gone():
        return within(5, lambda: not window.dialogs()[1])

    os.mkdir(app.data)
    app.write("front.txt", "claude")
    process = app.start()
    started.append(process)
    window = Window(process)
    window.open()
    check(user32.SendMessageW(window.item(TABS), TCM_GETITEMCOUNT, 0, 0) == 2 and shows(PULSE)
          and not shows(SUGGESTED), "the window opens on the first of two pages")
    turn_to(1)
    check(shows(SUGGESTED) and shows(KEY_ACTION) and not shows(PULSE) and not shows(CLAUDE_BUTTON)
          and shows(STATUS) and shows(STARTUP), "the keys page takes the place of the lights page")
    check(not user32.IsWindowEnabled(window.item(KEY_MORE)) and assigned() is None, "every control is its own at first")

    window.click(SUGGESTED)
    check(within(5, lambda: config_of(app).get("Keys")), "the suggested layout is stored")
    check([chosen(row)["Action"] for row in ("Left", "Middle", "Right", "Press", "Turn")] ==
          ["ai-attention", "ai-dictate", "ai-stop", "media-mute", "volume"], "as the design has it")
    check(within(5, lambda: assigned() is True), "and its keys are lent")
    check(user32.IsWindowEnabled(window.item(KEY_MORE + 1)), "dictation has details to give")

    user32.SendMessageW(window.dialog, WM_ACTIVATE, 1, 0)
    check(within(5, lambda: press(process, RIGHT) or window.text(KEY_HINT) == "That was the right key."),
          "a key pressed while the page is in front is shown")
    check(done() == [], "and its action is not done")
    check(within(5, lambda: window.text(KEY_HINT).startswith("Press a key")), "it is shown for a moment only")
    user32.SendMessageW(window.dialog, WM_ACTIVATEAPP, 0, 0)
    check(within(5, lambda: press(process, RIGHT) or done()[:2] == ["down Esc", "up Esc"]),
          "with another app in front it acts")
    user32.SendMessageW(window.dialog, WM_ACTIVATE, 1, 0)
    time.sleep(0.3)
    before = len(done())
    press(process, RIGHT)
    time.sleep(0.3)
    check(len(done()) == before, "and not once the page is in front again")
    turn_to(0)
    check(within(5, lambda: press(process, RIGHT) or len(done()) > before), "it acts while the lights page is in front")
    turn_to(1)
    user32.SendMessageW(window.dialog, WM_ACTIVATE, 1, 0)
    window.close()
    before = len(done())
    check(within(5, lambda: press(process, RIGHT) or len(done()) > before), "and once the window is closed")

    window.open()
    turn_to(1)
    choose(0, "Keyboard: Copy")
    check(within(5, lambda: chosen("Left")["Action"] == "copy"), "a choice from the list is stored")
    # As the arrow keys, Enter and Esc do in the open list.
    box = window.item(KEY_ACTION)
    for key, action, what in ((0x1B, "copy", "leaving the open list with Esc changes nothing"),
                              (0x0D, "paste", "Enter takes what is marked in it")):
        user32.SendMessageW(box, CB_SHOWDROPDOWN, 1, 0)
        user32.SendMessageW(box, WM_KEYDOWN, 0x28, 1)
        time.sleep(0.8)
        check(chosen("Left")["Action"] == "copy", "moving in the open list chooses nothing yet")
        user32.SendMessageW(box, WM_KEYDOWN, key, 1)
        check(within(3, lambda: chosen("Left")["Action"] == action), what)
        time.sleep(0.3)
    choose(0, "Keyboard: Copy")
    check(within(5, lambda: chosen("Left")["Action"] == "copy"), "and it can be chosen back")
    choose(3, "Keyboard: Enter")
    check(within(5, lambda: "have not read" in window.text(KEY_WARNING)), "Enter comes with its warning")
    old = selected(0)
    choose(0, "Keyboard: A shortcut of your own")
    dialog = details("an action that needs a shortcut asks for it")
    push(dialog, IDCANCEL)
    check(gone() and within(5, lambda: selected(0) == old) and chosen("Left")["Action"] == "copy",
          "cancelling puts the old choice back")
    choose(0, "Keyboard: A shortcut of your own")
    dialog = details("it asks again")
    box = user32.GetDlgItem(dialog, SHORTCUT)
    user32.SendMessageW(box, WM_KEYDOWN, 0x11, 0x1D << 16 | 1)
    user32.SendMessageW(box, WM_KEYDOWN, ord("K"), 0x25 << 16 | 1)
    check(read(dialog, SHORTCUT) == "Ctrl+K", "what is pressed in the box is shown")
    put(dialog, SHORTCUT, "no such key")
    push(dialog, IDOK)
    time.sleep(0.3)
    check(window.dialogs()[1] and "not a shortcut" in read(dialog, DETAIL_PROBLEM), "what is no shortcut is refused")
    put(dialog, SHORTCUT, "ctrl + esc")
    push(dialog, IDOK)
    check(gone() and within(5, lambda: chosen("Left") == {"Action": "shortcut", "Value": "Ctrl+Esc", "Value2": ""}),
          "a shortcut that was typed is stored")

    choose(0, "AI: Open an AI app")
    dialog = details("an action for one AI app asks which")
    names = user32.GetDlgItem(dialog, TOOL_CHOICE)
    check(user32.SendMessageW(names, CB_GETCOUNT, 0, 0) == 2 and read(dialog, TOOL_CHOICE) == "Claude",
          "of all there are, with the first marked")
    user32.SendMessageW(names, CB_SETCURSEL, 1, 0)
    push(dialog, IDOK)
    check(gone() and within(5, lambda: chosen("Left") == {"Action": "ai-open", "Value": "codex", "Value2": ""}),
          "and the one chosen is stored")
    window.click(KEY_MORE)
    dialog = details("its details can be opened again")
    check(read(dialog, TOOL_CHOICE) == "Codex", "and show that one")
    push(dialog, IDCANCEL)
    check(gone(), "and closed")

    choose(4, "Keyboard: Two shortcuts of your own")
    dialog = details("the dial's own shortcuts are asked for")
    put(dialog, SHORTCUT, "Ctrl+Minus")
    put(dialog, SHORTCUT + 1, "Ctrl+Plus")
    push(dialog, IDOK)
    check(gone() and within(5, lambda: chosen("Turn") ==
                            {"Action": "shortcuts", "Value": "Ctrl+Minus", "Value2": "Ctrl+Plus"}), "both are stored")

    choose(3, "Open: An app, file, folder or web page")
    dialog = details("something to open is asked for")
    put(dialog, TARGET, "javascript:x")
    push(dialog, IDOK)
    time.sleep(0.3)
    check(window.dialogs()[1] and "https://" in read(dialog, DETAIL_PROBLEM), "another kind of address is refused")
    put(dialog, TARGET, "https://example.com/")
    push(dialog, IDOK)
    check(gone() and within(5, lambda: chosen("Press")["Value"] == "https://example.com/"), "a web page is stored")

    window.click(KEY_MORE + 1)
    dialog = details("the details of dictation open")
    check([read(dialog, SHORTCUT + i) for i in range(3)] == ["RightCtrl", "Ctrl+Shift+D", "Space"],
          "with the three shortcuts")
    put(dialog, SHORTCUT + 1, "Enter")
    push(dialog, IDOK)
    time.sleep(0.3)
    check(window.dialogs()[1] and "Enter" in read(dialog, DETAIL_PROBLEM), "dictation refuses Enter")
    put(dialog, SHORTCUT + 1, "Ctrl+Shift+M")
    user32.SendMessageW(user32.GetDlgItem(dialog, WHERE), CB_SETCURSEL, 2, 0)
    push(dialog, IDOK)
    changed = {"Apps": {"codex": "Ctrl+Shift+M"}, "Terminals": {}, "Where": "claude"}
    check(gone() and within(5, lambda: chosen("Dictation") == changed), "and stores what was changed")

    window.click(SUGGESTED)
    check(within(5, lambda: chosen("Left")["Action"] == "ai-attention") and chosen("Dictation") == changed,
          "the suggested layout keeps the dictation settings")
    window.click(OWN_KEYS)
    check(within(5, lambda: all(chosen(row)["Action"] == "own" for row in ("Left", "Middle", "Right", "Press", "Turn")))
          and within(5, lambda: assigned() is False), "the user's own keys are brought back")
    check(chosen("Dictation") == changed, "which keeps the dictation settings too")

    keys = os.path.join(app.data, "keys.json")
    os.remove(keys)
    os.mkdir(keys)  # it can be neither read nor written now
    window.click(SUGGESTED)
    check(within(8, lambda: "keys.json" in window.text(PROBLEM)), "a problem with the keys is shown in the window")
    window.click(OWN_KEYS)
    os.rmdir(keys)
    choose(0, "Keyboard: A shortcut of your own")
    details("a question that is left open")
    check(app.run("--quit") == 0 and process.wait(10) == 0, "--quit ends the app all the same")
    check(chosen("Left")["Action"] == "own", "and nothing was chosen")


def main(exe):
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as free:
        free.bind(("127.0.0.1", PORT))  # fails if something has the port already
    with tempfile.TemporaryDirectory(prefix="tapalight-e2e-") as root:
        app = App(exe, root)
        started = []
        os.mkdir(os.path.join(root, "window"))
        os.mkdir(os.path.join(root, "power"))
        os.mkdir(os.path.join(root, "keys"))
        os.mkdir(os.path.join(root, "page"))
        os.mkdir(os.path.join(root, "dictation"))
        os.mkdir(os.path.join(root, "upgrade"))
        os.mkdir(os.path.join(root, "upgrade3"))
        try:
            run_tests(app, started)
            window_tests(App(exe, os.path.join(root, "window")), started)
            power_tests(App(exe, os.path.join(root, "power")), started)
            keys_tests(App(exe, os.path.join(root, "keys")), started)
            dictation_tests(App(exe, os.path.join(root, "dictation")), started)
            upgrade_tests(App(exe, os.path.join(root, "upgrade")), started)
            upgrade_from_0_3_tests(App(exe, os.path.join(root, "upgrade3")), started)
            page_tests(App(exe, os.path.join(root, "page")), started)
        finally:
            for process in started:  # only ones started here
                if process.poll() is None:
                    process.kill()
                    process.wait(10)
    print("e2e passed")


def run_tests(app, started):
    ours = re.compile(r"Tapalight-.*-[0-9a-f]{16}$")
    before = pipes()
    first = app.start()
    started.append(first)
    served = within(10, lambda: any(ours.match(p) for p in pipes() - before))
    check(served and first.poll() is None, "the test copy runs and serves a pipe of its own")

    for event, fields, look in (
            ("UserPromptSubmit", {}, RUNNING),
            ("PreToolUse", {"tool_name": "Bash", "tool_use_id": "t1"}, RUNNING),
            ("PermissionRequest", {"tool_name": "Bash"}, ATTENTION),
            ("PostToolUse", {"tool_name": "Bash", "tool_use_id": "t1"}, RUNNING),
            ("Stop", {}, DONE)):
        app.send(event, **fields)
        check(within(5, lambda: app.painted() is True and app.wrote(look)), "%s: painted" % event)
    app.send("SessionEnd")
    check(within(5, lambda: app.painted() is False), "SessionEnd: the user's own lighting is back")

    check(app.run() == 0 and first.poll() is None, "a second copy exits 0 and leaves the first running")

    app.send("UserPromptSubmit")
    check(within(5, lambda: app.painted() is True), "painted again")
    check(app.run("--quit") == 0, "--quit exits 0")
    check(first.wait(10) == 0, "the app ends")
    check(app.painted() is False, "--quit restored the lighting")
    check(app.run("--quit") == 0, "--quit with nothing running exits 0")

    # An app that is killed leaves its colour; --quit then restores it by itself.
    killed = app.start()
    started.append(killed)
    check(within(10, lambda: any(ours.match(p) for p in pipes() - before)), "a new copy runs")
    app.send("UserPromptSubmit")
    check(within(5, lambda: app.painted() is True), "painted by the new copy")
    killed.kill()
    killed.wait(10)
    check(app.run("--quit") == 0 and app.painted() is False, "--quit restores after a copy that was killed")

    # A silent asker holds the pipe of a running app: --quit must keep trying, not restore beside it.
    live = app.start()
    started.append(live)
    check(within(10, lambda: any(ours.match(p) for p in pipes() - before)), "a third copy runs")
    pipe = next(p for p in pipes() - before if ours.match(p))
    app.send("UserPromptSubmit")
    check(within(5, lambda: app.painted() is True), "painted by the third copy")
    silent = open("\\\\.\\pipe\\" + pipe, "r+b", buffering=0)
    code = app.run("--quit")
    silent.close()
    check(code == 0 and within(5, lambda: live.poll() is not None), "--quit gets past a silent asker and the app ends")
    check(app.painted() is False, "and the lighting is restored")
    live.kill()
    live.wait(10)

    # An app that is there (its mutex) but never answers: the keypad is left to it.
    mute = app.start()
    started.append(mute)
    check(within(10, lambda: any(ours.match(p) for p in pipes() - before)), "a fourth copy runs")
    app.send("UserPromptSubmit")
    check(within(5, lambda: app.painted() is True), "painted by the fourth copy")
    mute.kill()
    mute.wait(10)
    suffix = pipe.rsplit("-", 1)[1]
    mutex = kernel32.CreateMutexW(None, False, "Local\\Tapalight-" + suffix)
    began = time.monotonic()
    code = app.run("--quit")
    took = time.monotonic() - began
    check(code == 2 and 18 < took < 28, "--quit exits 2 after about 20 s of no answer (%s, %.0f s)" % (code, took))
    check(app.painted() is True, "and leaves the lighting alone")
    kernel32.CloseHandle(mutex)
    check(app.run("--quit") == 0 and app.painted() is False, "once the mutex is gone --quit restores")

    impostor(pipe, b"restored %d\r\n" % os.getpid())  # names a process that does not end
    check(app.run("--quit") == 2, "--quit exits 2 if the app does not end in 10 s")

    listing = sorted(os.listdir(app.data))
    check(app.run("--disconnect-all") == 0, "--disconnect-all exits 0")
    check(not os.listdir(app.claude) and not os.listdir(app.codex) and sorted(os.listdir(app.data)) == listing,
          "--disconnect-all with nothing connected creates nothing")

    settings = os.path.join(app.claude, "settings.json")
    with open(settings, "w", encoding="utf-8") as f:
        f.write("not json tapalight-hook")
    check(app.run("--disconnect-all") == 1, "--disconnect-all exits 1 for a file it cannot change")
    with open(os.path.join(app.data, "last-error.txt"), encoding="utf-8") as f:
        check("settings.json" in f.read(), "and leaves the reason in last-error.txt")

    check(app.run("--probe") == 0, "--probe of the pretend keypad exits 0")
    with open(os.path.join(app.data, "probe.txt"), encoding="utf-8") as f:
        check(f.read().count("LED ") == 4, "and records its four LEDs")


if __name__ == "__main__":
    if len(sys.argv) != 2:
        fail("usage: python -I e2e.py <Tapalight.exe>")
    main(sys.argv[1])
