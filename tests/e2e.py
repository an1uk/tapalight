"""The real app with a pretend keypad, driven through the real hook: python -I tests/e2e.py build/Tapalight.exe
Names after it run only those groups, as in "... build/Tapalight.exe sweep theme"; main() has the names.
Beside it must be Tapalight-many.exe, the same with 20 tools (tests/many_tools.cpp).

Safe beside an installed, running Tapalight. Every start of the program goes through App.command(), which
refuses to run it without --simulate and temporary folders, and nothing that reaches the control pipe is
sent until the test copy has been seen to serve a pipe of its own.
"""
import collections
import ctypes
import functools
import json
import os
import re
import socket
import statistics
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
    """Whether it comes to hold in that time. A file that is not written yet has none of its entries, so a
    missing one counts as not yet."""
    def held():
        try:
            return holds()
        except (KeyError, IndexError):
            return False

    end = time.monotonic() + seconds
    while time.monotonic() < end:
        if held():
            return True
        time.sleep(0.02)
    return held()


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


class SecurityAttributes(ctypes.Structure):
    _fields_ = [("length", wintypes.DWORD), ("descriptor", ctypes.c_void_p), ("inherit", wintypes.BOOL)]


def owned_by_user():
    """Security for a pipe that this user owns, as the app's own pipe is. Left alone, what an administrator
    makes belongs to the Administrators group, and the app rightly takes such a pipe for someone else's."""
    advapi32 = ctypes.WinDLL("advapi32", use_last_error=True)
    kernel32.GetCurrentProcess.restype = wintypes.HANDLE
    advapi32.OpenProcessToken.argtypes = [wintypes.HANDLE, wintypes.DWORD, ctypes.POINTER(wintypes.HANDLE)]
    advapi32.GetTokenInformation.argtypes = [wintypes.HANDLE, ctypes.c_int, ctypes.c_void_p, wintypes.DWORD,
                                             ctypes.POINTER(wintypes.DWORD)]
    advapi32.ConvertSidToStringSidW.argtypes = [ctypes.c_void_p, ctypes.POINTER(wintypes.LPWSTR)]
    advapi32.ConvertStringSecurityDescriptorToSecurityDescriptorW.argtypes = [
        wintypes.LPCWSTR, wintypes.DWORD, ctypes.POINTER(ctypes.c_void_p), ctypes.c_void_p]
    token, size, text = wintypes.HANDLE(), wintypes.DWORD(), wintypes.LPWSTR()
    buffer = ctypes.create_string_buffer(256)
    descriptor = ctypes.c_void_p()
    if not (advapi32.OpenProcessToken(kernel32.GetCurrentProcess(), 8, ctypes.byref(token))  # TOKEN_QUERY
            and advapi32.GetTokenInformation(token, 1, buffer, 256, ctypes.byref(size))  # TokenUser
            and advapi32.ConvertSidToStringSidW(ctypes.c_void_p.from_buffer(buffer).value, ctypes.byref(text))
            and advapi32.ConvertStringSecurityDescriptorToSecurityDescriptorW(
                "O:" + text.value, 1, ctypes.byref(descriptor), None)):
        fail("the pretended pipe's owner could not be set")
    return SecurityAttributes(ctypes.sizeof(SecurityAttributes), descriptor.value, False)


def impostor(pipe, reply):
    """Answers one asker on the test copy's pipe name, as an app that never ends would."""
    server = kernel32.CreateNamedPipeW("\\\\.\\pipe\\" + pipe, 3, 0, 1, 256, 256, 0, ctypes.byref(owned_by_user()))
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
        self.data, self.claude, self.codex, self.many = (
            os.path.join(self.root, n) for n in ("data", "claude", "codex", "many"))
        for folder in (self.claude, self.codex, self.many):
            os.mkdir(folder)
        self.env = dict(os.environ, TAPALIGHT_DATA=self.data, CLAUDE_CONFIG_DIR=self.claude,
                        CODEX_HOME=self.codex, TAPALIGHT_MANY=self.many, TAPALIGHT_PORT=str(PORT))
        self.env.pop("CLAUDE_CODE_HOST_SESSION_ID", None)  # there if this is run from a chat of Claude's app

    def command(self, *options):
        temporary = os.path.realpath(tempfile.gettempdir()) + os.sep
        for name in ("TAPALIGHT_DATA", "CLAUDE_CONFIG_DIR", "CODEX_HOME", "TAPALIGHT_MANY"):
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

    def send(self, event, tool="claude", session_id="e2e", **fields):
        message = dict(hook_event_name=event, session_id=session_id, **fields)
        subprocess.run([self.hook, tool], input=json.dumps(message).encode(), env=self.env,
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

    def light(self, led):
        """The last write, including changes to just one key."""
        for line in reversed(self.lines("lights.txt")):
            if line.startswith(str(led) + " ") and len(line.split()) == 2:
                slot = line.split()[1]
                if len(slot) == 16:
                    return int(slot[:2], 16), slot[8:14].upper()
        return None

    def write(self, name, text):
        """As a whole, so that the app never finds half of it."""
        file = os.path.join(self.data, name)
        with open(file + ".new", "w", encoding="utf-8") as f:
            f.write(text)

        def replaced():
            try:
                os.replace(file + ".new", file)
                return True
            except PermissionError:  # the app is reading the old one
                return False

        if not within(2, replaced):
            fail("cannot write " + name)

    def remove(self, name):
        file = os.path.join(self.data, name)

        def removed():
            try:
                os.remove(file)
                return True
            except FileNotFoundError:
                return True
            except PermissionError:
                return False

        if not within(2, removed):
            fail("cannot remove " + name)

    def keys(self):
        try:
            with open(os.path.join(self.data, "keys.json"), encoding="utf-8") as f:
                return json.load(f)
        except (OSError, ValueError):  # not there yet, or being replaced
            return {}

    def assigned(self):
        """Whether keys are said to be lent; None if they never were."""
        return self.keys().get("Assigned")

    def lines(self, name):
        try:
            with open(os.path.join(self.data, name), encoding="utf-8") as f:
                return f.read().split("\n")[:-1]
        except OSError:
            return []

    def done(self):
        """What the pressed keys would have done."""
        return self.lines("actions.txt")

    def sends(self, key):
        """The first layer last written to that key of the pretend keypad."""
        written = [line.split() for line in self.lines("keypad.txt") if line.startswith("write %d " % key)]
        return written[-1][2] if written else None


# The settings window, driven only by messages to the test copy's own windows, found by its process id.
user32 = ctypes.WinDLL("user32", use_last_error=True)
user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))  # so that sizes are those the app has, on every screen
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
STATUS, MINUTES, PROBLEM, DEFAULTS, STYLE, CLAUDE_TEXT, CLAUDE_BUTTON, CODEX_BUTTON = \
    102, 106, 109, 108, 140, 201, 202, 206
STARTUP, TABS = 110, 111
ALERT_LABEL, ALERT, ALERT_SOUND = 114, 115, 116
# The page of the keys: the list of layouts, the picture of the keypad with its five controls, and under it what the
# control that is selected can do: a few choices, then a list of all the others.
LAYOUT, PICTURE, KEY_HINT, KEY_TITLE, KEY_CHOICE, KEY_CHOICES, KEY_OTHER, KEY_MORE, KEY_WARNING = \
    161, 162, 163, 164, 165, 7, 172, 173, 174
OFFER, USE_LAYOUT, CHOOSE_OWN, KEYCAP, BM_GETCHECK = 176, 177, 178, 180, 0xF0
REVIEW = "Review chats"
VIBE, SESSIONS, OWN_KEYS, CUSTOM = "Vibe coding (recommended)", "Sessions and volume", "My keypad's own keys", "Custom"
CAPS = ("Left key", "Middle key", "Right key", "Dial press", "Dial turn")
SHORTCUT, TARGET, WHERE, DETAIL_PROBLEM, TOOL_CHOICE, IDOK, IDCANCEL = 300, 311, 314, 315, 317, 1, 2
ABOUT_ICON, MESSAGE_TEXT, MESSAGE_OTHER = 320, 331, 332
TOOL_LIST, ABOUT, SOURCE_LINK, SUPPORT_LINK, ABOUT_NAME, DICTATION_NOTE = 112, 113, 321, 322, 323, 316
SWEEP_NOTE, TOOLS_NOTE, TRY, LIGHTS_PAGE, KEYS_PAGE, TOOLS_PAGE = 103, 104, 150, 0, 1, 2
PICK_COLOUR, PRESET, PRESET_SPAN, MN_GETHMENU = 500, 510, 16, 0x1E1
MN_BUTTONDOWN, MN_BUTTONUP = 0x1ED, 0x1EF
PRESETS = ["Red", "Orange", "Yellow", "Green", "Cyan", "Blue", "Purple", "Pink", "White"]
STYLES = ["Solid", "Pulse", "Sweep", "Sweep there and back"]
FIRST_TOOL, TOOL_SPAN, NAME, STATE, BUTTON, CANNOT = 200, 4, 0, 1, 2, 3
WM_VSCROLL, WM_MOUSEWHEEL, WM_NEXTDLGCTL, SB_TOP, SB_BOTTOM = 0x115, 0x20A, 0x28, 6, 7
VK_TAB, VK_RETURN, VK_PRIOR, VK_NEXT, VK_END, VK_HOME, VK_UP, VK_DOWN = 0x09, 0x0D, 0x21, 0x22, 0x23, 0x24, 0x26, 0x28
VK_LEFT, VK_RIGHT = 0x25, 0x27
WM_ACTIVATE, WM_ACTIVATEAPP, WM_KEYDOWN, WM_COMMAND = 0x06, 0x1C, 0x100, 0x111
TCM_GETITEMCOUNT, TCM_SETCURFOCUS = 0x1304, 0x1330
CB_GETCOUNT, CB_GETCURSEL, CB_SETCURSEL, CB_SHOWDROPDOWN, CB_FINDSTRINGEXACT, CBN_SELCHANGE = \
    0x146, 0x147, 0x14E, 0x14F, 0x158, 1
CB_GETLBTEXT, STM_GETICON = 0x148, 0x171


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


class GuiThreadInfo(ctypes.Structure):
    _fields_ = [("size", wintypes.DWORD), ("flags", wintypes.DWORD), ("active", wintypes.HWND),
                ("focus", wintypes.HWND), ("capture", wintypes.HWND), ("menu", wintypes.HWND),
                ("moving", wintypes.HWND), ("caret", wintypes.HWND), ("place", wintypes.RECT)]


class MonitorInfo(ctypes.Structure):
    _fields_ = [("size", wintypes.DWORD), ("whole", wintypes.RECT), ("work", wintypes.RECT), ("flags", wintypes.DWORD)]


user32.MonitorFromWindow.restype = wintypes.HMONITOR
user32.GetMonitorInfoW.argtypes = [wintypes.HMONITOR, ctypes.POINTER(MonitorInfo)]
user32.SetWindowPos.argtypes = [wintypes.HWND, wintypes.HWND] + [ctypes.c_int] * 4 + [wintypes.UINT]
user32.GetIconInfo.argtypes = [wintypes.HANDLE, wintypes.LPVOID]


def work_area(monitor):
    info = MonitorInfo(size=ctypes.sizeof(MonitorInfo))
    user32.GetMonitorInfoW(monitor, ctypes.byref(info))
    return info.work


def monitors():
    found = []

    @ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HMONITOR, wintypes.HDC, ctypes.POINTER(wintypes.RECT), wintypes.LPARAM)
    def each(monitor, *_):
        found.append(monitor)
        return True

    user32.EnumDisplayMonitors(None, None, each, 0)
    return found


def dpi_of(window):
    return user32.GetDpiForWindow(wintypes.HWND(window))


def move(window, left, top):
    user32.SetWindowPos(window, None, left, top, 0, 0, 0x15)  # its size, order and activation stay
    time.sleep(0.5)


def other_scales(window):
    """Moves the window to a monitor of each other scale there is, and back at the end."""
    before, seen = rect(window), {dpi_of(window)}
    for monitor in monitors():
        area = work_area(monitor)
        move(window, area.left + 20, area.top)
        if dpi_of(window) not in seen:
            seen.add(dpi_of(window))
            yield dpi_of(window) * 100 // 96
    move(window, before.left, before.top)
    if len(seen) == 1:
        print("--  not checked: moving to another scale, as every monitor has the same")


def fits(window):
    r, area = rect(window), work_area(user32.MonitorFromWindow(wintypes.HWND(window), 2))
    return r.bottom - r.top <= area.bottom - area.top


def rect(window):
    r = wintypes.RECT()
    user32.GetWindowRect(wintypes.HWND(window), ctypes.byref(r))
    return r


def text_of(window):
    buffer = ctypes.create_unicode_buffer(8192)
    user32.SendMessageW(window, WM_GETTEXT, 8192, ctypes.addressof(buffer))
    return buffer.value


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
        """A control of the window, or of the list of tools in it."""
        return user32.GetDlgItem(self.dialog, ident) or user32.GetDlgItem(self.list(), ident)

    def list(self):
        return user32.GetDlgItem(self.dialog, TOOL_LIST)

    def tools(self):
        """The names of the tools and their first ids, from the top row down."""
        rows = [(rect(self.item(ident)).top, text_of(self.item(ident)), ident)
                for ident in range(FIRST_TOOL, 300, TOOL_SPAN) if self.item(ident)]
        return [(name, ident) for _, name, ident in sorted(rows)]

    def seen(self, ident):
        """Whether all of that control in the list is within what the list shows."""
        control, whole = rect(self.item(ident)), rect(self.list())
        return whole.top <= control.top and control.bottom <= whole.bottom

    def focus(self):
        """The id of the control with the focus."""
        info = GuiThreadInfo(size=ctypes.sizeof(GuiThreadInfo))
        user32.GetGUIThreadInfo(user32.GetWindowThreadProcessId(wintypes.HWND(self.dialog), None), ctypes.byref(info))
        return user32.GetDlgCtrlID(wintypes.HWND(info.focus))

    def key(self, key):
        """Says to the control with the focus that a key was pressed."""
        info = GuiThreadInfo(size=ctypes.sizeof(GuiThreadInfo))
        user32.GetGUIThreadInfo(user32.GetWindowThreadProcessId(wintypes.HWND(self.dialog), None), ctypes.byref(info))
        user32.PostMessageW(info.focus, WM_KEYDOWN, key, 1)

    def put_focus(self, control, arrow=0):
        """Gives a control the focus as Windows itself would, or as it does for an arrow key: there it also clicks
        a choice that is not marked, the key still being down. 0 as the control takes the focus away."""
        mine, theirs = kernel32.GetCurrentThreadId(), user32.GetWindowThreadProcessId(wintypes.HWND(self.dialog), None)
        user32.PeekMessageW(ctypes.byref(wintypes.MSG()), None, 0, 0, 0)  # this thread is to have a queue to share
        if not user32.AttachThreadInput(mine, theirs, True):
            fail("the test could not share the window's keyboard")
        try:
            keys = (ctypes.c_ubyte * 256)()
            user32.GetKeyboardState(keys)
            for key in (VK_LEFT, VK_UP, VK_RIGHT, VK_DOWN):
                keys[key] = 0x80 if key == arrow else 0
            user32.SetKeyboardState(keys)
            user32.SetFocus(wintypes.HWND(control))
            if arrow and not user32.SendMessageW(wintypes.HWND(control), BM_GETCHECK, 0, 0):
                user32.SendMessageW(wintypes.HWND(control), BM_CLICK, 1, 0)
            keys[arrow] = 0
            user32.SetKeyboardState(keys)
        finally:
            user32.AttachThreadInput(mine, theirs, False)

    def away_and_back(self):
        """Another window comes to the front and this one again: Windows keeps the focus for it, and gives it back."""
        user32.SendMessageW(self.dialog, WM_ACTIVATE, 0, 0)
        self.put_focus(0)
        user32.SendMessageW(self.dialog, WM_ACTIVATE, 1, 0)

    def text(self, ident):
        return text_of(self.item(ident))

    def type(self, ident, text):
        buffer = ctypes.create_unicode_buffer(text)
        user32.SendMessageW(self.item(ident), WM_SETTEXT, 0, ctypes.addressof(buffer))

    def click(self, ident):
        user32.PostMessageW(self.item(ident), BM_CLICK, 0, 0)

    def turn_to(self, page):
        user32.SendMessageW(self.item(TABS), TCM_SETCURFOCUS, page, 0)

    def cap(self, control):
        """One of the five controls in the picture of the keypad, in the order of CAPS."""
        return user32.GetDlgItem(self.item(PICTURE), KEYCAP + control)

    def caps(self):
        """What each control of the picture says it does."""
        return [text_of(self.cap(control)) for control in range(len(CAPS))]

    def select(self, control):
        """A click on that control of the picture. One that is offered only is first taken as it is."""
        user32.SendMessageW(self.item(CHOOSE_OWN), BM_CLICK, 0, 0)
        user32.SendMessageW(self.cap(control), BM_CLICK, 0, 0)

    def choices(self):
        """The few choices for the control that is selected, each with whether it is the one in force."""
        found = [(self.text(KEY_CHOICE + i), user32.SendMessageW(self.item(KEY_CHOICE + i), BM_GETCHECK, 0, 0) == 1)
                 for i in range(KEY_CHOICES)]
        return [choice for choice in found if choice[0]]

    def choose(self, control, name):
        """A click on one of the few choices for that control."""
        self.select(control)
        for i in range(KEY_CHOICES):
            if self.text(KEY_CHOICE + i) == name:
                return user32.PostMessageW(self.item(KEY_CHOICE + i), BM_CLICK, 0, 0)
        fail("%s has no choice called %s" % (CAPS[control], name))

    def take(self, ident, name):
        """Marks that line of a list that is closed, as a letter typed in it does."""
        box, text = self.item(ident), ctypes.create_unicode_buffer(name)
        index = user32.SendMessageW(box, CB_FINDSTRINGEXACT, ctypes.c_size_t(-1).value, ctypes.addressof(text))
        if index < 0:
            fail("there is no line called " + name)
        user32.SendMessageW(box, CB_SETCURSEL, index, 0)
        user32.PostMessageW(self.dialog, WM_COMMAND, CBN_SELCHANGE << 16 | ident, box)
        return index

    def pick(self, control, name):
        """For that control, one of the actions that are in the list of all the others."""
        self.select(control)
        return self.take(KEY_OTHER, name)

    def set_layout(self, name):
        user32.SendMessageW(self.item(CHOOSE_OWN), BM_CLICK, 0, 0)
        return self.take(LAYOUT, name)

    def style(self, row):
        """The style chosen for that status, by name."""
        return STYLES[user32.SendMessageW(self.item(STYLE + row), CB_GETCURSEL, 0, 0)]

    def set_style(self, row, name):
        user32.SendMessageW(self.item(STYLE + row), CB_SETCURSEL, STYLES.index(name), 0)
        user32.PostMessageW(self.dialog, WM_COMMAND, CBN_SELCHANGE << 16 | (STYLE + row), self.item(STYLE + row))

    def ask(self, what):
        """The dialog that is up now."""
        check(within(5, lambda: self.dialogs()[1]), what)
        time.sleep(0.2)
        return Dialog(self, self.dialogs()[1][0])


class Dialog:
    """A dialog or message box in front of the window."""
    def __init__(self, window, handle):
        self.window, self.handle = window, handle

    def item(self, ident):
        return user32.GetDlgItem(self.handle, ident)

    def text(self, ident):
        return text_of(self.item(ident))

    def put(self, ident, text):
        buffer = ctypes.create_unicode_buffer(text)
        user32.SendMessageW(self.item(ident), WM_SETTEXT, 0, ctypes.addressof(buffer))

    def push(self, ident):
        user32.PostMessageW(self.item(ident), BM_CLICK, 0, 0)

    def choices(self, ident):
        """What a drop-down list offers."""
        texts = []
        for index in range(user32.SendMessageW(self.item(ident), CB_GETCOUNT, 0, 0)):
            buffer = ctypes.create_unicode_buffer(256)
            user32.SendMessageW(self.item(ident), CB_GETLBTEXT, index, ctypes.addressof(buffer))
            texts.append(buffer.value)
        return texts

    def choose(self, ident, name):
        user32.SendMessageW(self.item(ident), CB_SETCURSEL, self.choices(ident).index(name), 0)
        user32.SendMessageW(self.handle, WM_COMMAND, CBN_SELCHANGE << 16 | ident, self.item(ident))

    def shows(self, ident):
        return bool(user32.IsWindowVisible(self.item(ident)))

    def close(self):
        user32.PostMessageW(self.handle, WM_CLOSE, 0, 0)

    def gone(self):
        return within(5, lambda: not self.window.dialogs()[1])


# What the test copy's windows look like. Nothing else on the screen is ever looked at.
gdi32 = ctypes.WinDLL("gdi32")
for name in ("CreateCompatibleDC", "SelectObject", "CreateDIBSection"):
    getattr(gdi32, name).restype = wintypes.HANDLE
gdi32.CreateCompatibleDC.argtypes = gdi32.DeleteDC.argtypes = gdi32.DeleteObject.argtypes = [wintypes.HANDLE]
gdi32.SelectObject.argtypes = [wintypes.HANDLE, wintypes.HANDLE]
gdi32.CreateDIBSection.argtypes = [wintypes.HANDLE, wintypes.LPVOID, wintypes.UINT, ctypes.POINTER(ctypes.c_void_p),
                                   wintypes.HANDLE, wintypes.DWORD]
user32.PrintWindow.argtypes = [wintypes.HWND, wintypes.HANDLE, wintypes.UINT]
user32.GetGuiResources.argtypes = [wintypes.HANDLE, wintypes.DWORD]
WM_SETTINGCHANGE, WM_CONTEXTMENU, WM_CANCELMODE, WM_CHANGEUISTATE, WM_THEMECHANGED = 0x1A, 0x7B, 0x1F, 0x127, 0x31A
SPI_SETHIGHCONTRAST, COLOR_HIGHLIGHT = 0x43, 13
COLOUR, TRY = 130, 150
EDGE, MARKED = 0x9B9B9B, 0x005FB8  # as theme.h has them


class Picture:
    def __init__(self, window, pid):
        owner = wintypes.DWORD()
        user32.GetWindowThreadProcessId(wintypes.HWND(window), ctypes.byref(owner))
        if owner.value != pid:
            fail("refusing to take a picture of another program's window")
        r = rect(window)
        self.left, self.top, self.width, self.height = r.left, r.top, r.right - r.left, r.bottom - r.top
        info = (ctypes.c_int32 * 10)(40, self.width, -self.height, 1 | 32 << 16)
        bits, dc = ctypes.c_void_p(), gdi32.CreateCompatibleDC(None)
        bitmap = gdi32.CreateDIBSection(dc, info, 0, ctypes.byref(bits), None, 0)
        before = gdi32.SelectObject(dc, bitmap)
        inside = wintypes.POINT()
        user32.ClientToScreen(wintypes.HWND(window), ctypes.byref(inside))
        self.edge = inside.x - r.left
        self.title = inside.y - r.top  # the rows of the title bar, which only the second way below shows as it is
        parts = []
        for way, times in ((0, 5), (2, 1)):
            taken = []
            for _ in range(times):
                if not user32.PrintWindow(window, dc, way):
                    fail("a window of the test copy gave no picture")
                gdi32.GdiFlush()
                taken.append(ctypes.string_at(bits, self.width * self.height * 4))
                time.sleep(0.03)
            # Now and then the last control is not in it, in light and before there was a dark theme too.
            parts.append(min(set(taken), key=lambda shot: max(collections.Counter(memoryview(shot).cast("I")).values())))
        above = self.width * self.title * 4
        gdi32.SelectObject(dc, before)
        gdi32.DeleteObject(bitmap)
        gdi32.DeleteDC(dc)
        self.pixels = [pixel & 0xFFFFFF for pixel in memoryview(parts[1][:above] + parts[0][above:]).cast("I")]

    def part(self, control):
        """The pixels of that control, row by row."""
        r = rect(control)
        left, right = max(0, r.left - self.left), min(self.width, r.right - self.left)
        return [self.pixels[y * self.width + left:y * self.width + right]
                for y in range(max(0, r.top - self.top), min(self.height, r.bottom - self.top))]

    def differs(self, other):
        """The share of the pixels that are clearly not the same, but for the title and frame: another window may have
        come to the front."""
        if (self.width, self.height) != (other.width, other.height):
            return 1
        both = [pair for y in range(self.title, self.height - self.edge)
                for pair in zip(*(p.pixels[y * p.width + p.edge:(y + 1) * p.width - p.edge] for p in (self, other)))]
        return sum(a != b and contrast(a, b) > 1.2 for a, b in both) / len(both)


@functools.lru_cache(None)
def lightness(colour):
    def part(value):
        value /= 255
        return value / 12.92 if value <= 0.04045 else ((value + 0.055) / 1.055) ** 2.4
    return 0.2126 * part(colour >> 16) + 0.7152 * part(colour >> 8 & 255) + 0.0722 * part(colour & 255)


def contrast(a, b):
    a, b = lightness(a), lightness(b)
    return (max(a, b) + 0.05) / (min(a, b) + 0.05)


def ground(rows):
    """The colour there is most of."""
    return collections.Counter(pixel for row in rows for pixel in row).most_common(1)[0][0]


def children(window):
    found = []

    @ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)
    def each(child, _):
        if user32.IsWindowVisible(child):
            found.append(child)
        return True

    user32.EnumChildWindows(wintypes.HWND(window), each, 0)
    return found


def class_of(window):
    kind = ctypes.create_unicode_buffer(64)
    user32.GetClassNameW(wintypes.HWND(window), kind, 64)
    return kind.value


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
    check(not user32.IsWindowVisible(user32.GetDlgItem(window.dialogs()[1][0], MESSAGE_OTHER)),
          "with OK alone, as Claude Code asks nobody to trust the hooks")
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

    # The alert is off until it is chosen, and the sound goes with it.
    window.open()
    check(window.text(ALERT) == "Never" and not user32.IsWindowEnabled(window.item(ALERT_SOUND)), "no alert at first")
    window.take(ALERT, "When its app is not in front")
    check(within(3, lambda: config_of(app).get("Alert") == "away" and user32.IsWindowEnabled(window.item(ALERT_SOUND))),
          "the alert is stored, and may have a sound")
    window.click(ALERT_SOUND)
    check(within(3, lambda: config_of(app).get("AlertSound") is True), "which is stored too")
    window.put_focus(window.item(ALERT_SOUND))
    window.take(ALERT, "Never")  # as the wheel does over it, which leaves the focus where it is
    check(within(3, lambda: not user32.IsWindowEnabled(window.item(ALERT_SOUND))) and window.focus() == ALERT,
          "without an alert there is no sound to choose, and the keyboard goes to the choice of the alert")
    window.take(ALERT, "When its app is not in front")
    check(within(3, lambda: config_of(app).get("Alert") == "away"), "and it is chosen again")
    for page, shown in ((KEYS_PAGE, False), (TOOLS_PAGE, False), (LIGHTS_PAGE, True)):
        window.turn_to(page)
        check(all(bool(user32.IsWindowVisible(window.item(ident))) == shown
                  for ident in (ALERT_LABEL, ALERT, ALERT_SOUND)), "and is on the page of the lights only: %d" % page)
    window.close()

    # The Defaults button is about the lights: what the user chose for the keys and the alert stays.
    window.open()
    window.click(DEFAULTS)
    check(within(3, lambda: minutes(app) == 2), "Defaults brings the lights' own settings back")
    check(config_of(app)["Keys"]["Left"] == chosen and config_of(app)["Alert"] == "away",
          "and leaves the keys and the alert as the user set them")
    window.close()

    # What the user just tried and could not do is shown until the window closes.
    config = os.path.join(app.data, "config.json")
    os.remove(config)
    os.mkdir(config)  # it cannot be written over now
    window.open()
    window.set_style(0, "Pulse")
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
    write("front.txt", "codex")
    process = app.start()
    started.append(process)
    check(within(10, lambda: assigned() is True and keys_window(process.pid)), "chosen actions lend keys")
    events = windows(process.pid, "Tapalight.Events")[0]
    check(within(5, lambda: press(process, RIGHT) or done()), "a pressed key does its action")
    check(done()[:2] == ["down Esc", "up Esc"], "which is the one chosen")
    count = len(done())
    press(process, LEFT)
    time.sleep(0.3)
    check(app.sends(LEFT) == layer(1, 0x06) and len(done()) == count, "a plain key is the keypad's to send, not ours")
    user32.SendMessageW(events, WM_DEVICECHANGE, DEVNODES_CHANGED, 0)

    tap = ["down Ctrl+Shift+D", "up Ctrl+Shift+D"]
    write("held.txt", "")
    before = len(done())
    press(process, MIDDLE)
    time.sleep(0.5)
    check(done()[before:] == tap, "dictation is on while the keypad's key is held")
    app.remove("held.txt")
    check(within(2, lambda: done()[before:] == tap * 2), "and ends with it")

    write("held.txt", "")
    before = len(done())
    press(process, MIDDLE)
    user32.SendMessageW(events, WM_POWERBROADCAST, SUSPEND, 0)
    check(done()[before:] == tap * 2 and assigned() is False,
          "suspend ends it and gives the keys back before it returns")
    user32.SendMessageW(events, WM_POWERBROADCAST, RESUME, 0)
    check(within(5, lambda: assigned() is True), "resume lends them again")
    time.sleep(0.5)
    before = len(done())
    press(process, MIDDLE)
    check(app.run("--quit") == 0 and process.wait(10) == 0, "--quit while a key is held ends the app")
    check(done()[before:] == tap * 2 and assigned() is False, "and ends dictation and gives the keys back")

    killed = app.start()
    started.append(killed)
    check(within(10, lambda: assigned() is True), "keys lent by another copy")
    killed.kill()
    killed.wait(10)
    check(app.run("--quit") == 0 and assigned() is False, "--quit gives them back after a copy that was killed")


def picker_tests(app, started):
    """The list of chats: what it shows, that it takes nothing from the app in front, and where it goes."""
    press_dial, turn_left, turn_right = 3, 4, 5

    def chat(tool, session, folder, event="PermissionRequest", host=None):
        message = dict(hook_event_name=event, session_id=session, cwd="C:\\Work\\" + folder, tool_name="Bash")
        env = dict(app.env, CLAUDE_CODE_HOST_SESSION_ID=host) if host else app.env
        subprocess.run([app.hook, tool], input=json.dumps(message).encode(), env=env, timeout=10, check=True)
        time.sleep(0.2)  # so that each began at a time of its own

    def shown():
        return windows(process.pid, "Tapalight.Picker")

    def rows():
        return [line for window in shown() for line in text_of(window).split("\n")]

    os.mkdir(app.data)
    app.write("theme.txt", "dark")
    app.write("front.txt", "claude")
    app.write("config.json", json.dumps({"Keys": {"Left": {"Action": "ai-choose"}, "Press": {"Action": "media-mute"},
                                                  "Turn": {"Action": "volume"}}}))
    process = app.start()
    started.append(process)
    check(within(10, lambda: app.assigned() is True and keys_window(process.pid)), "a copy with a key that chooses")
    check(within(5, lambda: press(process, LEFT) or app.done()), "the key acts")
    check(app.done()[0].startswith("tell Tapalight has heard of no AI chat") and not shown(),
          "without a chat it says so and shows no list")

    thread = "0199a213-81c0-7800-8aa1-bbab2a035a53"
    chat("claude", "one", "Quince", host="local_e2e-1")
    chat("codex", thread, "Medlar")
    chat("claude", "three", "Sorrel", "UserPromptSubmit")
    time.sleep(0.5)
    names = ["Codex, Medlar, Bash permission, under 1 min, Chat link",
             "Claude Code, Quince, Bash permission, under 1 min, Chat link",
             "Claude Code, Sorrel, Working, Check tab"]
    press(process, LEFT)
    check(within(2, lambda: rows() == ["> " + names[0], "  " + names[1], "  " + names[2]]),
          "the list has the newest wait first, and it is chosen")
    dial = (press_dial, turn_left, turn_right)
    check(within(2, lambda: all(app.sends(key) == layer(0, 0x6E + key) for key in dial)),
          "the dial is lent the neutral keys")
    window = shown()[0]
    front = wintypes.DWORD()
    user32.GetWindowThreadProcessId(wintypes.HWND(user32.GetForegroundWindow()), ctypes.byref(front))
    check(front.value != process.pid, "the app in front stays there")
    picture, r = Picture(window, process.pid), rect(window)
    area = work_area(user32.MonitorFromWindow(wintypes.HWND(window), 2))
    check(area.left <= r.left < r.right <= area.right and area.top <= r.top < r.bottom <= area.bottom,
          "it is all on the screen")
    lines = [picture.pixels[y * picture.width:(y + 1) * picture.width] for y in range(picture.height)]
    below = [row[2:-2] for row in lines[picture.height * 2 // 3:-2]]
    back = ground(below)
    readable = max(contrast(back, pixel) for pixel in {pixel for row in below for pixel in row}) > 4.5
    check(lightness(back) < 0.1 and readable,
          "and is dark, with words that can be read, though no other window was opened")
    check(any(MARKED in row for row in lines[:picture.height // 3]), "and the chosen row stands out")
    # The picture may have taken longer than the list stays: then it is opened again.
    moved = lambda: rows()[:2] == ["  " + names[0], "> " + names[1]]
    press(process, turn_right)
    if not within(1, moved):
        press(process, LEFT)
        check(within(2, lambda: all(app.sends(key) == layer(0, 0x6E + key) for key in dial)), "and again")
        for _ in range(4):  # Tapalight hears of the dial only a moment after the keypad does
            press(process, turn_right)
            if within(0.5, moved):
                break
    check(moved(), "a turn moves the choice")
    press(process, press_dial)
    press(process, press_dial)  # as a hand that is not sure of the first does
    check(within(2, lambda: not shown()), "the dial's press closes the list")
    check(app.done()[-3:] == ["list closed", "link claude://code/continue?session=local_e2e-1",
                              "tell The list had just closed, so that press did nothing."],
          "and opens that chat, and a second press at once does nothing more")
    check(within(4, lambda: not any(app.sends(key) == layer(0, 0x6E + key) for key in dial)),
          "and the dial has its own functions back a moment later")
    press(process, LEFT)
    press(process, LEFT)
    check(within(2, lambda: not shown()) and app.done()[-1] == "link codex://threads/" + thread,
          "two presses open the newest wait")

    press(process, LEFT)
    check(within(2, shown), "the list opens again")
    check(within(6, lambda: not shown()) and app.done()[-1] == "list closed", "and goes by itself, opening nothing")
    press(process, LEFT)
    check(within(2, shown), "and once more")
    check(app.run("--quit") == 0 and process.wait(10) == 0 and app.assigned() is False,
          "--quit while it is open ends the app")
    for name in os.listdir(app.data):
        with open(os.path.join(app.data, name), "rb") as f:
            held = f.read()
            if any(folder in held for folder in (b"Quince", b"Medlar", b"Sorrel")):
                fail(name + " holds the name of a folder")
    check(True, "no file holds the name of a folder")


def review_tests(app, started):
    """Exercise the Review chats layout with overlapping requests from two chats in the same folder."""
    dial, turn_right = 3, 5
    os.mkdir(app.data)
    app.write("front.txt", "claude")
    actions = dict(Left="ai-accept", Middle="ai-dictate", Right="ai-stop", Press="ai-review", Turn="scroll")
    app.write("config.json", json.dumps({"Keys": {key: {"Action": name} for key, name in actions.items()}}))
    process = app.start()
    started.append(process)
    check(within(10, lambda: app.assigned() is True and keys_window(process.pid)), "Review chats is ready")

    def ask(session, request):
        event = dict(hook_event_name="PermissionRequest", session_id=session, tool_use_id=request,
                     cwd="C:\\Work\\api", tool_name="Bash")
        subprocess.run([app.hook, "codex"], input=json.dumps(event).encode(), env=app.env, timeout=10, check=True)
        time.sleep(0.2)

    def rows():
        return [line for w in windows(process.pid, "Tapalight.Picker") for line in text_of(w).split("\n")]

    def dial_mode():
        slots = [line.split()[1] for line in app.lines("lights.txt") if line.startswith("3 ")]
        return slots[-1][:2] if slots else None

    ask("one", "a")
    check(within(5, lambda: app.wrote(ATTENTION) and dial_mode() == "00"),
          "one chat needs attention and the dial is steady for a direct link")
    press(process, dial)
    press(process, LEFT)
    check(not rows() and app.done()[0] == "link codex://threads/one" and len(app.done()) == 2
          and "Check the chat" in app.done()[1], "one chat opens directly and an immediate Accept is discarded")
    ask("two", "b")
    ask("two", "c")
    check(within(2, lambda: dial_mode() == "02"), "the dial pulses when there is a choice")
    press(process, dial)
    first = "Codex, [A] api, 2 permission requests, under 1 min, Chat link"
    second = "Codex, [B] api, Bash permission, under 1 min, Chat link"
    check(within(2, lambda: rows() == ["> " + first, "  " + second]), "the same folder has two distinct chats")
    press(process, turn_right)
    press(process, LEFT)
    check(within(2, lambda: rows() == ["  " + first, "> " + second]) and "selected chat" in app.done()[-1],
          "Accept leaves the choice alone")
    press(process, dial)
    press(process, LEFT)
    press(process, RIGHT)
    check(app.done().count("link codex://threads/one") == 2 and "down Enter" not in app.done()
          and app.done()[-2:] == ["down Esc", "up Esc"], "only the dial navigates, and Stop still works immediately")
    ask("one", "d")
    press(process, dial)
    check(within(2, lambda: rows() == ["> " + second.replace("Bash permission", "2 permission requests"), "  " + first]),
          "the letters follow the chats when their order changes")
    press(process, RIGHT)
    check(within(2, lambda: not rows()) and app.done()[-2:] == ["down Esc", "up Esc"], "Stop closes the list")
    time.sleep(1.1)
    press(process, LEFT)
    check(app.done()[-2:] == ["down Enter", "up Enter"], "a fresh press can accept again")

    for session in ("one", "two"):
        event = dict(hook_event_name="SessionEnd", session_id=session)
        subprocess.run([app.hook, "codex"], input=json.dumps(event).encode(), env=app.env, timeout=10, check=True)
    check(within(3, lambda: app.painted() is False), "no chats restores the lights")
    app.send("PermissionRequest", cwd="C:\\Work\\docs", tool_name="Bash")
    check(within(3, lambda: dial_mode() == "02"), "a chat without a specific link also pulses")
    press(process, dial)
    check(within(2, lambda: rows() == ["> Claude Code, docs, Bash permission, under 1 min, Waiting list"]),
          "a link to the whole waiting list needs a choice even for one chat")
    press(process, dial)
    check(app.done()[-1] == "link claude://code/needs-input", "the second press opens the waiting list")
    check(app.run("--quit") == 0 and process.wait(10) == 0 and app.assigned() is False
          and app.painted() is False and dial_mode() == "54", "Review chats gives back the keys and the lights")


def tray_controls(process):
    """Drive only the simulated app's own menu loop, including nested submenus."""
    owner = windows(process.pid, "Tapalight.Events")[0]
    by_position = False

    def menus():
        return [w for w in windows(process.pid, "#32768") if user32.IsWindowVisible(w)]

    def entries(window):
        m = ctypes.c_void_p(user32.SendMessageW(window, MN_GETHMENU, 0, 0))
        result = []
        for i in range(user32.GetMenuItemCount(m)):
            text = ctypes.create_unicode_buffer(256)
            user32.GetMenuStringW(m, i, text, 256, 0x400)
            result.append((text.value.strip(), user32.GetMenuState(m, i, 0x400) & 0x80))
        return result

    def open_menu():
        area = work_area(user32.MonitorFromWindow(wintypes.HWND(owner), 1))
        user32.PostMessageW(owner, TRAY, area.top + 40 << 16 | area.left + 40, WM_CONTEXTMENU | 1 << 16)
        if not within(3, menus):
            fail("the dashboard did not open")
        return menus()[0]

    def activate(window, name, key):
        nonlocal by_position
        items = entries(window)
        position = next((i for i, (text, _) in enumerate(items) if text.startswith(name)), None)
        if position is None:
            fail("the menu had no " + name + " in " + str(items))

        def selected():
            return next((i for i, (_, lit) in enumerate(entries(window)) if lit), None)

        # Wine handles posted menu keys. Windows can ignore them on the hidden tray owner.
        # Only navigate until the row is confirmed, so the command is always sent just once.
        if not by_position:
            user32.PostMessageW(owner, WM_KEYDOWN, VK_HOME, 1)
            if within(0.5, lambda: selected() is not None):
                for _ in items:
                    before = selected()
                    if before == position:
                        user32.PostMessageW(owner, WM_KEYDOWN, key, 1)
                        return
                    user32.PostMessageW(owner, WM_KEYDOWN, VK_DOWN, 1)
                    if not within(1, lambda: selected() not in (None, before)):
                        break
            by_position = True

        # Click the item by position on this process's popup, without moving the system pointer.
        current = entries(window) if window in menus() else []
        if position >= len(current) or current[position][0] != items[position][0]:
            fail("the popup changed before selecting " + name)
        for message in (MN_BUTTONDOWN, MN_BUTTONUP):
            if not user32.PostMessageW(window, message, position, 0):
                fail("could not select " + name)

    def submenu(window, title):
        previous = set(menus())
        activate(window, title, VK_RIGHT)
        if not within(2, lambda: set(menus()) - previous):
            fail("no submenu for " + title)
        return next(w for w in menus() if w not in previous)

    def choose(window, name):
        activate(window, name, VK_RETURN)
        if not within(2, lambda: not menus()):
            fail("the menu stayed open after choosing " + name)

    return open_menu, entries, submenu, choose


def multi_tests(app, started):
    """Two per-chat keys, the other sessions on the dial, then a waiting-only dial."""
    dial, red, dark = 3, (0, "FF0000"), (0, "000000")
    os.mkdir(app.data)
    app.write("front.txt", "codex")

    def launch(left, middle, press_action):
        actions = dict(Left=left, Middle=middle, Right="ai-stop", Press=press_action, Turn="scroll")
        app.write("config.json", json.dumps({"Keys": {k: {"Action": v} for k, v in actions.items()}}))
        process = app.start()
        started.append(process)
        check(within(10, lambda: app.assigned() is True and keys_window(process.pid)
                     and windows(process.pid, "Tapalight.Events")), "the test keys are ready")
        return process

    def event(session, name, **fields):
        app.send(name, "codex", session, cwd="C:\\Work\\" + session, **fields)

    def lights(a, b, others):
        return within(3, lambda: [app.light(key) for key in (LEFT, MIDDLE, RIGHT, dial)] == [a, b, red, others])

    def rows():
        return [line for w in windows(process.pid, "Tapalight.Picker") for line in text_of(w).split("\n")]

    process = launch("ai-slot-a", "ai-slot-b", "ai-choose")
    open_menu, entries, submenu, choose = tray_controls(process)
    event("api", "UserPromptSubmit")
    check(lights(RUNNING, dark, dark), "the first chat takes the left key, and Stop is red")
    event("web", "PermissionRequest", tool_use_id="one")
    check(lights(RUNNING, ATTENTION, dark), "a new wait takes the middle key without displacing the first chat")
    event("docs", "Stop")
    check(lights(RUNNING, ATTENTION, DONE), "the dial shows the finished third chat")
    press(process, LEFT)
    press(process, MIDDLE)
    check(app.done()[-2:] == ["link codex://threads/api", "link codex://threads/web"], "each key opens its chat")
    press(process, dial)
    check(within(2, lambda: len(rows()) == 3 and "Middle key" in rows()[0] and "Left key" in rows()[2]),
          "the dial always lists all three, with the keys identified")
    press(process, RIGHT)
    check(within(2, lambda: not rows()) and app.done()[-2:] == ["down Esc", "up Esc"], "Stop still sends Escape")
    choose(submenu(open_menu(), "Pin chat A"), "Codex  docs")
    check(lights(DONE, ATTENTION, RUNNING), "pinning changes the key and the remaining chats together")
    event("api", "PermissionRequest", tool_use_id="two")
    check(lights(DONE, ATTENTION, ATTENTION), "a new wait off the keys changes just the dial")
    press(process, LEFT)
    check(app.done()[-1] == "link codex://threads/docs", "the pinned key still visits the finished chat")
    pins = submenu(open_menu(), "Pin chat A")
    check(any("Left key (pinned)" in text for text, _ in entries(pins)), "the tray identifies the pin")
    choose(pins, "Use automatic assignment")
    check(lights(ATTENTION, ATTENTION, DONE), "returning to automatic assignment fills A with the other wait")

    def request(title, choice):
        choose(submenu(submenu(open_menu(), "Request reminders"), title), choice)

    request("Codex  api  Permission", "Remind me in 5 minutes")
    check(lights(RUNNING, ATTENTION, DONE), "snoozing one request leaves the other chat lit")
    event("api", "Elicitation", tool_use_id="three")
    check(lights(ATTENTION, ATTENTION, DONE), "a question in the snoozed chat lights the same key immediately")
    request("Codex  api  Question", "I've seen this")
    check(lights(RUNNING, ATTENTION, DONE), "acknowledging just the question leaves the first snooze intact")
    reminders = submenu(open_menu(), "Request reminders")
    labels = [text for text, _ in entries(reminders)]
    check(any("(seen)" in text for text in labels) and any("snoozed for 5 min" in text for text in labels),
          "both quiet requests remain available individually")
    choose(submenu(reminders, "Codex  api  Permission"), "Restore reminder")
    check(lights(ATTENTION, ATTENTION, DONE), "restoring a single reminder brings amber back")
    old = submenu(submenu(open_menu(), "Request reminders"), "Codex  api  Permission")
    event("api", "PostToolUse", tool_use_id="two")
    check(lights(RUNNING, ATTENTION, DONE), "the real answer retires the restored request")
    event("api", "PermissionRequest", tool_use_id="four")
    check(lights(ATTENTION, ATTENTION, DONE), "another request arrives while the menu is open")
    choose(old, "Remind me in 15 minutes")
    time.sleep(0.3)
    check(lights(ATTENTION, ATTENTION, DONE) and "down Enter" not in app.done(),
          "a stale menu cannot mute the newer request or send Enter")
    choose(open_menu(), "Pause until resumed")
    check(within(3, lambda: app.painted() is False), "pausing restores all four original lights")
    choose(open_menu(), "Resume")
    check(lights(ATTENTION, ATTENTION, DONE), "resuming restores the per-chat lights")
    check(app.run("--quit") == 0 and process.wait(10) == 0 and app.painted() is False
          and app.assigned() is False, "Multi-agent gives back the lights and keys")

    process = launch("ai-accept", "ai-dictate", "ai-review-waiting")
    event("work", "UserPromptSubmit")
    check(within(3, lambda: app.light(dial) == (2, "0000FF")), "even one non-waiting chat gets a list")
    press(process, dial)
    check(within(2, lambda: len(rows()) == 1 and "work" in rows()[0]), "the fallback list includes working chats")
    press(process, RIGHT)
    event("api", "PermissionRequest")
    check(within(3, lambda: app.light(dial) == (0, "FF8000")), "one exact wait among other chats gives a steady dial")
    press(process, dial)
    press(process, LEFT)
    check(not rows() and app.done()[-2] == "link codex://threads/api" and "Check the chat" in app.done()[-1],
          "the waiting chat opens directly with the Accept guard")
    event("web", "PermissionRequest")
    check(within(3, lambda: app.light(dial) == ATTENTION), "two waits pulse")
    press(process, dial)
    if not within(2, lambda: len(rows()) == 2):
        fail("the dial should list two waits, got %r and %r" % (rows(), app.done()[-5:]))
    event("docs", "Stop")
    time.sleep(0.4)
    current = rows()
    check(len(current) == 2 and all("permission" in row for row in current), "the list stays filtered while open")
    press(process, 5)
    press(process, dial)
    check(app.done()[-1] == "link codex://threads/api", "turning and pressing chooses the other wait")
    check(app.run("--quit") == 0 and process.wait(10) == 0 and app.painted() is False
          and app.assigned() is False, "the waiting-only dial restores the keypad")


def pad_tests(app, started):
    """Chat actions on a held dial, names local to the app and saved layouts shared across runs."""
    dial, turn, save_as, name_input = 3, 5, 179, 333
    os.mkdir(app.data)
    app.write("front.txt", "codex")
    actions = dict(Left="ai-slot-a", Middle="ai-slot-b", Right="ai-stop", Press="ai-choose", Turn="scroll")
    app.write("config.json", json.dumps({"Keys": {k: {"Action": v} for k, v in actions.items()}}))

    def launch():
        process = app.start()
        started.append(process)
        check(within(10, lambda: app.assigned() is True and keys_window(process.pid)), "the chat keys are ready")
        return process

    def rows():
        return [line for w in windows(process.pid, "Tapalight.Picker") for line in text_of(w).splitlines()]

    def dialog(title):
        def matching():
            return [w for w in window.dialogs()[1] if text_of(w) == title]
        if not within(3, matching):
            fail("missing dialog " + title)
        return Dialog(window, matching()[0])

    def manage():
        press(process, dial)
        check(within(2, lambda: rows() and "Login fix" in rows()[0]), "the dial shows the nickname")
        app.write("held.txt", "")
        press(process, dial)
        check(within(2, lambda: rows() and rows()[0] == "> Open chat"), "holding opens chat actions")
        app.remove("held.txt")
        time.sleep(0.12)
        check(rows()[0] == "> Open chat", "releasing the hold chooses nothing")

    def pick(label):
        current = rows()
        index = next((i for i, row in enumerate(current) if row[2:].startswith(label)), None)
        if index is None:
            fail("no " + label + " in " + str(current))
        for _ in range(index):
            press(process, turn)
        check(within(2, lambda: rows()[index].startswith("> " + label)), "the dial selects " + label)
        press(process, dial)

    process = launch()
    window = Window(process)
    open_menu, entries, submenu, choose = tray_controls(process)
    app.send("PermissionRequest", "codex", "chat", cwd="C:\\Code\\api", tool_name="Bash", tool_use_id="call")
    check(within(3, lambda: app.light(LEFT) == ATTENTION), "a chat is waiting on the left")
    choose(submenu(open_menu(), "Chat nicknames"), "Codex  api")
    naming = dialog("Chat nickname")
    naming.put(name_input, "Login fix")
    naming.push(IDOK)
    check(naming.gone(), "the nickname is accepted")
    time.sleep(0.25)
    reminders = submenu(open_menu(), "Request reminders")
    label = entries(reminders)[0][0]
    check("Login fix" in label and "Bash permission #" in label and "sec" in label,
          "the tray shows the nickname, operation and age")
    choose(submenu(reminders, "Codex  Login fix"), "I've seen this")
    check(within(3, lambda: app.light(LEFT) == RUNNING), "the request goes quiet")
    manage()
    pick("Restore reminder")
    check(within(3, lambda: app.light(LEFT) == ATTENTION and not rows()), "the dial restores that request")
    manage()
    pick("Pin to chat B")
    check(within(3, lambda: app.light(MIDDLE) == ATTENTION and not rows()), "the dial moves the chat to the middle")
    manage()
    pick("Remind me in 5 minutes")
    check(within(3, lambda: app.light(MIDDLE) == RUNNING and not rows()), "the dial snoozes the request")
    app.send("PermissionRequest", "codex", "chat", tool_name="Edit", tool_use_id="edit")
    check(within(3, lambda: app.light(MIDDLE) == ATTENTION), "a new request is still shown")
    manage()
    check(any("Edit permission" in row and "I've seen this" in row for row in rows()) and
          any("Bash permission" in row and "Restore reminder" in row for row in rows()),
          "the actions distinguish the active and snoozed operations")
    pick("I've seen this")
    check(within(3, lambda: app.light(MIDDLE) == RUNNING), "the second request can be acknowledged alone")
    manage()
    pick("Open chat")
    check(app.done()[-1] == "link codex://threads/chat", "the nickname never enters the link")
    app.send("Stop", "codex", "chat")
    check(within(3, lambda: app.light(MIDDLE) == DONE), "the result keeps its key")
    manage()
    pick("Clear finished result")
    check(within(3, lambda: app.painted() is False and not rows()) and "down Enter" not in app.done(),
          "clearing the result restores the keypad without sending Enter")

    window.open()
    window.turn_to(KEYS_PAGE)
    window.pick(0, "Keypad: Switch layout")
    check(within(3, lambda: config_of(app)["Keys"]["Left"]["Action"] == "switch-layout"), "a key can switch layouts")
    window.click(save_as)
    saving = dialog("Save layout")
    saving.put(name_input, "Multi-agent")
    check(not user32.IsWindowEnabled(saving.item(IDOK)), "built-in names are reserved")
    saving.put(name_input, "Focus & code")
    saving.push(IDOK)
    check(saving.gone() and within(3, lambda: window.text(LAYOUT) == "Focus & code"), "the saved layout has its name")
    check(config_of(app)["Layouts"]["Focus & code"]["Left"]["Action"] == "switch-layout"
          and "Login fix" not in json.dumps(config_of(app)), "saving keeps the layout and omits chat nicknames")
    window.set_layout("Multi-agent")
    check(within(3, lambda: config_of(app)["Keys"]["Left"]["Action"] == "ai-slot-a"), "a built-in layout is active")
    window.close()
    app.send("UserPromptSubmit", "codex", "other", cwd="api")
    check(within(3, lambda: app.light(LEFT) == RUNNING), "another chat arrives")
    press(process, dial)
    check(within(2, lambda: rows() and "api" in rows()[0]), "a chat list is open during the tray change")
    choose(submenu(open_menu(), "Switch layout"), "Focus && code")
    check(within(3, lambda: config_of(app).get("SelectedLayout") == "Focus & code" and
                 rows() == ["Layout  /  Focus & code"]), "the tray restores the named layout and briefly displays it")
    time.sleep(0.25)
    check(rows() == ["Layout  /  Focus & code"], "closing the previous list leaves the layout name visible")
    check(within(3, lambda: not rows()), "the layout message disappears")
    press(process, LEFT)
    check(within(3, lambda: len(rows()) == 6 and "Focus & code" in rows()[-1]), "the key offers built-in and saved layouts")
    pick("Multi-agent")
    check(within(3, lambda: config_of(app)["Keys"]["Left"]["Action"] == "ai-slot-a" and
                 rows() == ["Layout  /  Multi-agent"]), "the dial switches layout without opening Settings")
    check(app.run("--quit") == 0 and process.wait(10) == 0, "the copy closes with saved bindings")
    process = launch()
    window = Window(process)
    app.send("UserPromptSubmit", "codex", "chat", cwd="C:\\Code\\api")
    check(within(3, lambda: app.light(LEFT) == RUNNING), "the new run has the same session ID")
    press(process, dial)
    check(within(2, lambda: rows() and "api" in rows()[0] and "Login fix" not in rows()[0]), "the nickname was temporary")
    press(process, RIGHT)
    window.open()
    window.turn_to(KEYS_PAGE)
    window.set_layout("Focus & code")
    check(within(3, lambda: config_of(app)["Keys"]["Left"]["Action"] == "switch-layout"),
          "the layout is still selectable in settings after a restart")
    window.click(save_as)
    saving = dialog("Save layout")
    check(saving.text(name_input) == "Focus & code" and saving.text(IDOK) == "Replace",
          "saving over a named layout is explicit")
    saving.push(IDCANCEL)
    check(saving.gone(), "saving can be cancelled")
    window.close()

    open_menu, entries, submenu, choose = tray_controls(process)
    for button in (7, 6):  # IDNO, IDYES
        layouts = submenu(open_menu(), "Switch layout")
        choose(submenu(layouts, "Remove saved layout"), "Focus && code")
        removing = dialog("Remove layout")
        removing.push(button)
        check(removing.gone(), "the confirmation closes")
        if button == 7:
            check("Focus & code" in config_of(app)["Layouts"], "declining removal keeps the layout")
    check(within(3, lambda: "Layouts" not in config_of(app) and "SelectedLayout" not in config_of(app)
                 and config_of(app)["Keys"]["Left"]["Action"] == "switch-layout"),
          "removing a saved layout keeps the current keys")
    check(app.run("--quit") == 0 and process.wait(10) == 0 and app.assigned() is False and app.painted() is False,
          "the original keys and lights are back")


def dashboard_tests(app, started):
    """Use the tray without a dial. All key messages go to the simulated copy's own menu loop."""
    os.mkdir(app.data)
    app.write("config.json", json.dumps({"Keys": {"Left": {"Action": "ai-accept"}}}))
    app.write("front.txt", "codex")
    process = app.start()
    started.append(process)
    check(within(10, lambda: app.assigned() is True and windows(process.pid, "Tapalight.Events")),
          "a copy for reviewing chats from the tray")
    owner = windows(process.pid, "Tapalight.Events")[0]

    def event(tool, session, name, folder):
        msg = dict(hook_event_name=name, session_id=session, cwd="C:\\Work\\" + folder, tool_name="Bash")
        subprocess.run([app.hook, tool], input=json.dumps(msg).encode(), env=app.env, timeout=10, check=True)

    open_menu, entries, submenu, choose = tray_controls(process)
    event("claude", "one", "PermissionRequest", "api")
    event("claude", "one", "Elicitation", "api")
    event("codex", "two", "PermissionRequest", "frontend")
    event("codex", "work", "UserPromptSubmit", "docs")
    event("claude", "done", "Stop", "web")
    event("claude", "failed", "StopFailure", "services")
    check(within(3, lambda: app.wrote(ATTENTION)), "a wait wins over finished and failed chats")
    time.sleep(0.3)
    menu = open_menu()
    labels = [text for text, _ in entries(menu)]
    check(all(s in labels for s in ("2 chats need you", "1 working", "1 finished", "1 failed")),
          "tray counts chats once even with two requests")
    waiting = submenu(menu, "Review waiting chats")
    lines = [text for text, _ in entries(waiting)]
    check(len(lines) == 2 and any("1 question, 1 permission request" in line for line in lines),
          "the waiting list distinguishes both reasons and omits other chats")
    choose(waiting, "Codex  frontend")
    check(within(2, lambda: "link codex://threads/two" in app.done()), "the chosen waiting chat opens")
    press(process, LEFT)
    check("down Enter" not in app.done() and "Check the chat" in app.done()[-1], "tray visits guard Accept")

    choose(submenu(open_menu(), "All sessions"), "Codex  docs")
    check(within(2, lambda: "link codex://threads/work" in app.done()), "a working chat also opens by name")
    choose(submenu(open_menu(), "Clear finished sessions"), "Claude Code  web")
    time.sleep(0.3)
    menu = open_menu()
    labels = [text for text, _ in entries(menu)]
    check("1 finished" not in labels and "1 failed" in labels and "2 chats need you" in labels,
          "clearing one completion leaves the others alone")
    choose(menu, "Pause for 15 minutes")
    check(within(3, lambda: app.painted() is False), "the timed pause restores the keypad")
    choose(open_menu(), "Resume (")
    check(within(3, lambda: app.wrote(ATTENTION)), "resume brings back the current status")
    event("claude", "done", "UserPromptSubmit", "web")
    event("claude", "done", "Stop", "web")
    time.sleep(0.3)
    results = submenu(open_menu(), "Clear finished sessions")
    check(any("web" in line for line, _ in entries(results)), "the next completion of the same chat appears")
    event("claude", "done", "UserPromptSubmit", "web")
    event("claude", "done", "Stop", "web")
    time.sleep(0.3)
    choose(results, "Clear all shown results")
    time.sleep(0.3)
    menu = open_menu()
    labels = [text for text, _ in entries(menu)]
    check("1 finished" in labels and "1 failed" not in labels, "a stale menu leaves newer results untouched")
    user32.SendMessageW(owner, WM_CANCELMODE, 0, 0)
    check(app.run("--quit") == 0 and process.wait(10) == 0 and app.painted() is False, "the tray copy restores")


def dictation_tests(app, started):
    """Dictation in each app, and the ways it can be cut short: sign-out, and a copy that is killed."""
    done = app.done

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
    check(within(5, lambda: hold("terminal") < len(done())), "and does its action")
    app.remove("held.txt")
    check(within(2, lambda: done()[-1] == "up Space"), "and lets go")

    thread = "0199a213-81c0-7800-8aa1-bbab2a035a53"
    asks = dict(hook_event_name="PermissionRequest", session_id=thread, tool_name="Bash")
    subprocess.run([app.hook, "codex"], input=json.dumps(asks).encode(), env=app.env, timeout=10, check=True)
    check(within(5, lambda: press(process, LEFT) or done()[-1] == "link codex://threads/" + thread),
          "a Codex session that asks is opened by its whole id")

    tap = ["down Ctrl+Shift+D", "up Ctrl+Shift+D"]
    before = hold("codex")
    time.sleep(0.3)
    check(done()[before:] == tap, "Codex: one tap starts dictation")
    check(within(2, lambda: app.light(MIDDLE) == (2, "00FFFF") and app.light(LEFT) == ATTENTION),
          "the dictation key pulses cyan while the left key keeps its status colour")
    app.remove("held.txt")
    check(within(2, lambda: done()[before:] == tap * 2), "and another ends it when the key is let go")
    check(within(2, lambda: app.light(MIDDLE) == ATTENTION), "the dictation key returns to the session status")

    before = hold("terminal")
    time.sleep(0.5)
    said = done()[before:]
    check(len(said) > 1 and set(said) == {"down Space"}, "a terminal: Space is held, with a keyboard's repeats")
    app.remove("held.txt")
    check(within(2, lambda: done()[-1] == "up Space"), "and let go")
    time.sleep(0.2)
    check(done()[before:].count("up Space") == 1 and done()[-1] == "up Space", "once, with no repeat after it")

    before = hold("")
    time.sleep(0.3)
    check(done()[before:] == ["forward claude"], "no AI app in front: the chosen one is brought there first")
    app.write("front.txt", "claude")
    time.sleep(0.5)
    app.remove("held.txt")
    time.sleep(0.2)
    check(done()[before:] == ["forward claude"], "and is sent no key, as Claude would not hear it")
    check(within(2, lambda: app.light(MIDDLE) == (0, "00FFFF")), "steady cyan asks for the real press in Claude")

    before = hold("terminal")
    app.write("front.txt", "codex")
    time.sleep(0.2)
    app.remove("held.txt")
    check(within(2, lambda: done()[-1] == "up Space") and set(done()[before:]) == {"down Space", "up Space"},
          "the release goes where the press went")

    before = hold("codex")
    app.write("front.txt", "")
    app.remove("held.txt")
    time.sleep(0.6)
    check(done()[before:] == tap, "Codex left while the key is held: nothing is sent to another app")
    check(within(2, lambda: app.light(MIDDLE) == (0, "FF8000")), "steady amber while the stop tap waits for Codex")
    app.write("front.txt", "codex")
    check(within(2, lambda: done()[before:] == tap * 2), "and it is stopped once it is in front again")
    check(within(2, lambda: app.light(MIDDLE) == ATTENTION), "the amber reminder ends with that tap")

    before = hold("")
    app.remove("held.txt")
    time.sleep(0.3)
    app.write("front.txt", "claude")
    time.sleep(0.5)
    check(done()[before:] == ["forward claude"], "a key let go before the app is there dictates nothing")

    before = hold("codex")
    user32.SendMessageW(windows(process.pid, "Tapalight.Events")[0], WM_QUERYENDSESSION, 0, 0)
    check(done()[before:] == tap * 2 and app.assigned() is False,
          "sign-out gives the keys back before it returns, and ends dictation")
    press(process, MIDDLE)
    time.sleep(1.5)
    check(len(done()) == before + 4 and app.assigned() is False, "and nothing is lent or done afterwards")
    app.remove("held.txt")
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
    check(within(5, lambda: press(again, MIDDLE) or len(done()) > before + 4), "and takes them over")
    check(app.keys() == lent, "and still knows the user's own")
    check(app.run("--quit") == 0 and again.wait(10) == 0, "--quit ends it")
    check(app.assigned() is False and own(app.keys()), "and the user's own keys are back")


def layer(modifiers, code=0):
    """The first layer of a key that is a keyboard's, as App.sends() has it."""
    return bytes([1, 0, 0, 0, modifiers, code, 0, 0]).hex().upper()


def real_key_tests(app, started):
    """The keypad sends the key by itself where one is held to dictate. What is written to it is in keypad.txt."""
    real, neutral, own = layer(0x10), layer(0, 0x6F), "030000000C000000"
    os.mkdir(app.data)
    app.write("config.json", json.dumps({"Keys": {"Left": {"Action": "ai-attention"}, "Middle": {"Action": "ai-dictate"},
                                                  "Dictation": {"Where": "claude"}}}))
    process = app.start()
    started.append(process)
    check(within(10, lambda: app.assigned() is True and app.sends(MIDDLE) == neutral),
          "with no AI app in front the keypad sends its neutral key")
    check("011000" in app.keys()["Lent"][MIDDLE], "what it will send is known on disk")
    stamp = os.stat(os.path.join(app.data, "keys.json")).st_mtime_ns

    def traffic():
        return len(app.lines("keypad.txt"))

    def go(front, wanted):
        """Milliseconds from that app in front to its key on the keypad."""
        began = time.perf_counter()
        app.write("front.txt", front)
        if not within(5, lambda: app.sends(MIDDLE) == wanted):
            fail("the keypad does not send %s in %s" % (wanted, front or "any other app"))
        return (time.perf_counter() - began) * 1000

    time.sleep(0.5)
    before = traffic()
    changes = ("claude", real), ("codex", neutral), ("terminal", layer(0, 0x2C)), ("", neutral)
    times = [[go(*change) for change in changes] for _ in range(10)]
    # The middle one of each app's ten: a busy PC may hold up any single change for half a second. If the app were not
    # told of a change, and only saw it when it looks each second, most would take that long.
    usual = max(statistics.median(each) for each in zip(*times))
    check(usual <= 150, "a change to each of the apps is usually on the keypad within 150 ms (%.0f; the slowest took "
                        "%.0f)" % (usual, max(map(max, times))))
    time.sleep(0.3)
    said = app.lines("keypad.txt")[before:]
    check(len(said) == 160 and not [line for line in said if line.split()[1] != str(MIDDLE)],
          "with three reads and a write of that key alone")
    check(os.stat(os.path.join(app.data, "keys.json")).st_mtime_ns == stamp, "and nothing written to disk")
    before = traffic()
    for front in ("codex", "", "codex", ""):
        app.write("front.txt", front)
        time.sleep(0.1)
    check(traffic() == before, "a change that alters nothing leaves the keypad alone")

    go("claude", real)
    count = len(app.done())
    for _ in range(3):
        press(process, MIDDLE)
    time.sleep(0.3)
    check(len(app.done()) == count, "Tapalight sends nothing to Claude itself")
    app.write("down.txt", "011000")
    check(within(2, lambda: app.light(MIDDLE) == (2, "00FFFF")), "a held physical dictation shortcut pulses cyan")
    before = traffic()
    app.write("front.txt", "")
    time.sleep(0.5)
    check(traffic() == before, "Alt+Tab while the key is held: it is left alone")
    app.write("front.txt", "claude")
    time.sleep(0.2)
    app.write("front.txt", "")
    time.sleep(0.2)
    app.remove("down.txt")
    check(within(0.5, lambda: app.sends(MIDDLE) == neutral), "until it is up")
    check(within(2, lambda: app.painted() is False), "releasing it restores the original light at idle")
    check(len(app.done()) == count, "and nobody needs to let go of it")
    go("claude", real)
    app.write("down.txt", "011000")
    count = len(app.done())
    press(process, LEFT)
    check(app.done()[count:] == ["let go 011000", "tell Tapalight has heard of no AI chat that is running, waiting for "
                                 "you or just finished."],
          "another action lets go of the key that the keypad holds")
    app.write("down.txt", "011000")
    count = len(app.done())
    waited = go("", neutral)
    check(1500 < waited < 2700, "a key that seems to stay down holds it up for 2 s (%.0f ms)" % waited)
    check(within(1, lambda: app.done()[count:] == ["let go 011000"]), "and is let go of once")

    events = windows(process.pid, "Tapalight.Events")[0]
    go("claude", real)
    app.write("down.txt", "011000")
    count = len(app.done())
    user32.SendMessageW(events, WM_POWERBROADCAST, SUSPEND, 0)
    check(app.sends(MIDDLE) == own and app.assigned() is False and app.done()[count:] == ["let go 011000"],
          "suspend gives the user's own key back at once, and leaves none down")
    user32.SendMessageW(events, WM_POWERBROADCAST, RESUME, 0)
    check(within(5, lambda: app.sends(MIDDLE) == real), "resume lends the real key again")
    app.write("down.txt", "011000")
    check(app.run("--quit") == 0 and process.wait(10) == 0 and app.sends(MIDDLE) == own and app.assigned() is False,
          "and so does --quit")
    check(app.done()[count:] == ["let go 011000"] * 2, "with none left down")

    app.remove("keypad.txt")
    killed = app.start()
    started.append(killed)
    check(within(10, lambda: app.sends(MIDDLE) == real), "a copy started with Claude in front lends the real key")
    killed.kill()
    killed.wait(10)
    check(app.assigned() is True and "011000" in app.keys()["Lent"][MIDDLE], "one that is killed leaves word of it")
    check(app.run("--quit") == 0 and app.assigned() is False, "and --quit clears up after it")


def plain_key_tests(app, started):
    """The keypad sends every action that is a plain key, by the layout in use; Tapalight only what it cannot."""
    def use(**keys):
        app.write("config.json", json.dumps({"Keys": keys}))
        process = app.start()
        started.append(process)
        check(within(10, lambda: app.assigned() is True and keys_window(process.pid)), "a copy with plain keys runs")
        return process

    def end(process):
        check(app.run("--quit") == 0 and process.wait(10) == 0 and app.assigned() is False, "--quit ends it")

    os.mkdir(app.data)
    # As 0.3.1 stored them.
    process = use(Left={"Action": "undo"}, Middle={"Action": "media-play"}, Right={"Action": "media-mute"},
                  Turn={"Action": "undo-redo"})
    check(within(5, lambda: app.sends(5) == layer(1, 0x1C)), "the dial turned right: Ctrl+Y")
    check(app.sends(4) == app.sends(LEFT) == layer(1, 0x1D), "turned left, and the left key: Ctrl+Z")
    check(app.sends(RIGHT) == "0300000008000000", "mute is a media key")
    check(app.sends(MIDDLE) is None, "and the key that plays by itself is left as it is")
    time.sleep(0.5)
    before = len(app.lines("keypad.txt"))
    for front in ("claude", "terminal", ""):
        app.write("front.txt", front)
        time.sleep(0.1)
    check(len(app.lines("keypad.txt")) == before, "another app in front changes none of them")
    app.write("layout.txt", "french")
    check(within(2, lambda: app.sends(LEFT) == app.sends(4) == layer(1, 0x1A)), "a French keyboard has its Z elsewhere")
    app.remove("layout.txt")
    check(within(2, lambda: app.sends(LEFT) == app.sends(4) == layer(1, 0x1D)), "and it is put back with the layout")
    for key in range(6):
        press(process, key)
    time.sleep(0.3)
    check(app.done() == [], "Tapalight sends none of them as well")
    end(process)
    check(app.sends(LEFT) == "030000000E000000", "and the user's own key is back")

    process = use(Left={"Action": "shortcut", "Value": "Ctrl+A+B"}, Right={"Action": "shortcut", "Value": "Ctrl+A"})
    check(within(5, lambda: app.sends(LEFT) == layer(0, 0x70) and app.sends(RIGHT) == layer(1, 0x04)),
          "two keys at once are more than the keypad can send")
    check(within(5, lambda: press(process, LEFT) or app.done()), "so Tapalight sends them")
    time.sleep(0.3)
    check(app.done() == ["down Ctrl+A+B", "up Ctrl+A+B"], "once")
    end(process)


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
    check(window.text(LAYOUT) == OWN_KEYS, "every control keeps its own function")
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
    app.write("front.txt", "claude")
    check(within(2, lambda: app.sends(MIDDLE) == layer(0, 0x42)), "dictation in Claude keeps its shortcut, F9")
    app.write("front.txt", "terminal")
    check(within(2, lambda: app.sends(MIDDLE) == layer(1, 0x2C)), "and in a terminal, Ctrl+Space")
    press(process, MIDDLE)
    check(within(2, lambda: app.done()[-1] == "up Ctrl+Space"), "a press just before that is Tapalight's to send")
    window.open()
    window.set_style(0, "Pulse")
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
    rows = ("Left", "Middle", "Right", "Press", "Turn")
    vibe = ["Accept or send (Enter)", "Dictate (hold to talk)", "Stop or reject (Esc)",
            "Go to the session that needs you", "Scroll"]
    for_a_key = ["Accept or send (Enter)", "Stop or reject (Esc)", "Dictate (hold to talk)",
                 "Go to the session that needs you", "Switch mode", "Keep its own function", "Something else"]
    for_a_turn = ["Scroll", "Step through the AI sessions", "Volume", "Keep its own function", "Something else"]

    def shows(ident):
        return bool(user32.IsWindowVisible(window.item(ident)))

    def turn_to(page):
        user32.SendMessageW(window.item(TABS), TCM_SETCURFOCUS, page, 0)

    def chosen(row):
        within(2, lambda: "Keys" in config_of(app))  # it may be being replaced
        return config_of(app).get("Keys", {}).get(row, {"Action": None})

    def actions():
        return [chosen(row)["Action"] for row in rows]

    def in_force():
        """The one of the few choices that is marked."""
        return [name for name, marked in window.choices() if marked]

    def layouts():
        box = window.item(LAYOUT)
        return user32.SendMessageW(box, CB_GETCOUNT, 0, 0), window.text(LAYOUT)

    def selected():
        return user32.SendMessageW(window.item(KEY_OTHER), CB_GETCURSEL, 0, 0)

    def offered():
        return shows(OFFER) and shows(USE_LAYOUT) and shows(CHOOSE_OWN) and not shows(LAYOUT) \
            and not shows(KEY_CHOICE) and not shows(KEY_OTHER) and not shows(KEY_MORE) and not shows(KEY_TITLE)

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
    check(user32.SendMessageW(window.item(TABS), TCM_GETITEMCOUNT, 0, 0) == 3 and shows(STYLE) and shows(DEFAULTS)
          and not shows(PICTURE) and not shows(CLAUDE_BUTTON), "the window opens on the first of three pages")
    check(not shows(TOOLS_NOTE), "what is said about the list of tools is not on the first page")
    turn_to(TOOLS_PAGE)
    check(shows(TOOLS_NOTE) and "does not look for what is installed" in window.text(TOOLS_NOTE),
          "the page of the tools says that none is looked for")
    check(shows(CLAUDE_BUTTON) and shows(TOOL_LIST) and not shows(STYLE) and not shows(DEFAULTS) and not shows(PICTURE)
          and shows(STATUS) and shows(STARTUP) and shows(ABOUT), "the AI tools have a page of their own")
    turn_to(KEYS_PAGE)
    check(shows(PICTURE) and not shows(STYLE) and not shows(CLAUDE_BUTTON) and shows(STATUS) and shows(STARTUP),
          "the keys page takes the place of the lights page")

    # With every control still its own, the layout most used is offered, and nothing is done about it.
    check(offered(), "at first a layout is offered, in place of the choices")
    check(window.caps() == ["%s: %s (offered, not on yet)" % cap for cap in zip(CAPS, vibe)],
          "the picture says what each control would do, and that it does not yet")
    check(assigned() is None and "Keys" not in config_of(app), "showing it chooses and lends nothing")
    window.click(CHOOSE_OWN)
    check(within(5, lambda: shows(LAYOUT) and shows(KEY_CHOICE) and shows(KEY_OTHER) and shows(KEY_MORE)
                 and not shows(OFFER) and not shows(USE_LAYOUT) and not shows(CHOOSE_OWN)),
          '"Choose my own" brings the choices in its place')
    check(layouts() == (5, OWN_KEYS) and window.caps() == [cap + ": Keep its own function" for cap in CAPS],
          "with every control its own, as the list of layouts and the picture say")
    check(window.text(KEY_TITLE) == "Left key" and [name for name, _ in window.choices()] == for_a_key
          and in_force() == ["Keep its own function"], "the left key is the one to set, from what a key is mostly for")
    check(not user32.IsWindowEnabled(window.item(KEY_MORE)) and assigned() is None and "Keys" not in config_of(app),
          "and still nothing is chosen or lent")

    def place(choice):
        return rect(window.item(KEY_CHOICE + choice))

    # Side by side, so that the window is no higher than a small screen has room for.
    check(place(0).top < place(1).top < place(2).top and [place(i).top for i in (3, 4, 5)] == [place(i).top for i in range(3)]
          and place(3).left >= place(0).right and place(6).left == place(0).left and place(6).top > place(2).top
          and place(6).top < place(2).bottom + place(2).bottom - place(2).top
          and abs(rect(window.item(KEY_OTHER)).top - place(6).top) < place(6).bottom - place(6).top
          and rect(window.item(KEY_OTHER)).left >= place(6).right,
          "the choices stand in two columns of three, with the list of all the others under them")

    window.select(4)
    check(window.text(KEY_TITLE) == "Dial turn" and [name for name, _ in window.choices()] == for_a_turn
          and in_force() == ["Keep its own function"] and not shows(KEY_CHOICE + 5),
          "a click on the dial's ring brings what a turn is mostly for")
    check(place(0).top < place(1).top and [place(2).top, place(3).top] == [place(0).top, place(1).top]
          and place(4).left == place(0).left and place(1).top < place(4).top < place(1).bottom + place(1).bottom - place(1).top,
          "in two columns of two, the list close under them")
    for control in range(4):
        window.select(control)
        check(window.text(KEY_TITLE) == CAPS[control] and [name for name, _ in window.choices()] == for_a_key
              and shows(KEY_CHOICE + 6), "and one on the %s what it can do" % CAPS[control].lower())
    whole = rect(window.item(PICTURE))
    places = [rect(window.cap(control)) for control in range(5)]
    check(all(whole.left <= r.left < r.right <= whole.right and whole.top <= r.top < r.bottom <= whole.bottom
              for r in places) and all(a.right <= b.left for a, b in zip(places[:3], places[1:4])),
          "the controls are side by side within the picture")
    for scale in other_scales(window.dialog):
        places = [rect(window.cap(control)) for control in range(5)]
        check(fits(window.dialog) and all(a.right <= b.left for a, b in zip(places[:3], places[1:4]))
              and places[4].right <= rect(window.item(PICTURE)).right, "at %d %% too, and the window fits" % scale)

    # By the keyboard alone.
    user32.SendMessageW(window.dialog, WM_NEXTDLGCTL, window.cap(0), 1)
    check(window.focus() == KEYCAP and window.text(KEY_TITLE) == "Left key", "the focus on a control selects it")
    window.key(VK_RIGHT)
    check(within(3, lambda: window.focus() == KEYCAP + 1 and window.text(KEY_TITLE) == "Middle key"),
          "an arrow key goes to the next one")
    window.key(VK_TAB)
    check(within(3, lambda: window.focus() == KEY_CHOICE + 5), "and Tab from there to the choice in force")

    # Dictation works with each tool's own shortcut, so nothing is asked.
    window.choose(1, "Dictate (hold to talk)")
    check(within(5, lambda: chosen("Middle")["Action"] == "ai-dictate"), "a choice is stored")
    time.sleep(0.5)
    check(not window.dialogs()[1] and in_force() == ["Dictate (hold to talk)"], "dictation without a question")
    check(within(5, lambda: assigned() is True) and user32.IsWindowEnabled(window.item(KEY_MORE)),
          "its key is lent, and its details can be set up")
    check(layouts() == (6, CUSTOM) and window.caps()[1] == "Middle key: Dictate (hold to talk)",
          "the layout is then the user's own, and the picture shows the choice")
    window.choose(1, "Keep its own function")
    check(within(5, lambda: actions() == ["own"] * 5 and assigned() is False), "its own function gives the key back")
    check(layouts() == (5, OWN_KEYS), "and there is no layout of the user's own any more")

    # The layout offered, at one click.
    window.close()
    window.open()
    turn_to(KEYS_PAGE)
    check(offered() and "Keys" in config_of(app), "opened with every control its own again, the layout is offered again")
    window.click(USE_LAYOUT)
    check(within(5, lambda: actions() == ["ai-accept", "ai-dictate", "ai-stop", "ai-attention", "scroll"]),
          '"Use this layout" stores it, as the design has it')
    check(within(5, lambda: assigned() is True), "and its keys are lent")
    check(within(3, lambda: shows(LAYOUT) and shows(KEY_CHOICE) and not shows(OFFER) and not shows(USE_LAYOUT))
          and layouts() == (5, VIBE), "the page shows it by its name")
    check(window.caps() == ["%s: %s" % cap for cap in zip(CAPS, vibe)], "and the picture what each control does now")
    check(in_force() == ["Accept or send (Enter)"] and "Read what it approves" in window.text(KEY_WARNING),
          "the left key accepts, which comes with what to know about it")
    window.select(1)
    check(in_force() == ["Dictate (hold to talk)"] and user32.IsWindowEnabled(window.item(KEY_MORE)),
          "dictation has details to give")
    window.select(4)
    check(in_force() == ["Scroll"] and not user32.IsWindowEnabled(window.item(KEY_MORE)), "scrolling has none")

    # The focus alone chooses nothing. A choice that gets it says it was clicked, and Windows gives the focus back
    # to where it was each time the window returns to the front.
    user32.SendMessageW(window.dialog, WM_ACTIVATE, 1, 0)
    window.select(0)
    window.put_focus(window.item(KEY_CHOICE))
    check(window.focus() == KEY_CHOICE and in_force() == ["Accept or send (Enter)"], "the focus on the choice in force")
    press(process, MIDDLE)
    check(within(5, lambda: window.text(KEY_TITLE) == "Middle key") and in_force() == ["Dictate (hold to talk)"],
          "and a key pressed on the keypad, which is then the one to set")
    check(within(3, lambda: window.focus() == KEY_CHOICE + 2), "the focus goes to what that one does")
    window.away_and_back()
    time.sleep(0.3)
    check(actions()[:3] == ["ai-accept", "ai-dictate", "ai-stop"] and in_force() == ["Dictate (hold to talk)"],
          "another window in front and back again changes no key")
    window.put_focus(window.cap(0))
    check(within(3, lambda: window.text(KEY_TITLE) == "Left key"), "the focus on a control of the picture")
    press(process, RIGHT)
    check(within(5, lambda: window.text(KEY_TITLE) == "Right key" and window.focus() == KEYCAP + 2),
          "goes with a key pressed on the keypad too")
    window.away_and_back()
    time.sleep(0.3)
    check(window.text(KEY_TITLE) == "Right key", "so that it is still the one to set afterwards")
    # An arrow key that comes to a choice may be on its way to another.
    window.select(0)
    window.put_focus(window.item(KEY_CHOICE))
    window.put_focus(window.item(KEY_CHOICE + 1), VK_DOWN)
    time.sleep(0.2)
    check(actions()[0] == "ai-accept" and in_force() == ["Stop or reject (Esc)"], "a choice reached by an arrow key waits")
    window.put_focus(window.item(KEY_CHOICE + 3), VK_DOWN)
    check(within(3, lambda: actions()[0] == "ai-attention"), "and the one the arrows stop at is taken")
    time.sleep(0.3)
    check(actions()[0] == "ai-attention" and done() == [], "that one alone, and nothing is pressed for it")
    window.choose(0, "Accept or send (Enter)")
    check(within(5, lambda: actions()[0] == "ai-accept"), "a click takes a choice at once")
    user32.SendMessageW(window.item(KEY_CHOICE + 6), BM_CLICK, 0, 0)
    check(within(3, lambda: user32.SendMessageW(window.item(KEY_OTHER), 0x157, 0, 0))  # CB_GETDROPPEDSTATE
          and in_force() == ["Something else"] and window.focus() == KEY_OTHER,
          '"Something else" opens the list of all the rest')
    user32.SendMessageW(window.item(KEY_OTHER), CB_SHOWDROPDOWN, 0, 0)  # closed again, nothing taken
    check(within(3, lambda: in_force() == ["Accept or send (Enter)"]) and actions()[0] == "ai-accept",
          "and closed with nothing taken from it, the key is as it was")
    time.sleep(1.2)  # the key that was shown is no longer lit

    check(within(5, lambda: press(process, RIGHT) or window.text(KEY_HINT) == "That was the right key."),
          "a key pressed while the page is in front is shown")
    check(window.text(KEY_TITLE) == "Right key" and in_force() == ["Stop or reject (Esc)"],
          "and is the one to set now")
    check(done() == [], "and its action is not done")
    check(within(5, lambda: window.text(KEY_HINT).startswith("Press a key")), "it is shown for a moment only")
    check(window.text(KEY_TITLE) == "Right key", "and stays the one to set")
    user32.SendMessageW(window.dialog, WM_ACTIVATEAPP, 0, 0)
    check(within(5, lambda: press(process, RIGHT) or done()[:2] == ["down Esc", "up Esc"]),
          "with another app in front it acts")
    time.sleep(0.5)
    before = len(done())
    press(process, LEFT)
    check(within(5, lambda: len(done()) > before) and not time.sleep(0.5)
          and done()[before:] == ["down Enter", "up Enter"],
          "and the left key presses Enter once for a press, an AI app being in front")
    app.write("front.txt", "")
    time.sleep(0.5)
    before = len(done())
    press(process, LEFT)
    time.sleep(0.5)
    check(done()[before:] == ["tell Accept works only while an AI app, a terminal, VS Code or Cursor is in front."],
          "which it does not with any other program in front, and says so")
    press(process, LEFT)
    time.sleep(0.3)
    check(len(done()) == before + 1, "but not again for the next press")
    app.write("front.txt", "editor")
    time.sleep(0.5)
    before = len(done())
    press(process, LEFT)
    time.sleep(0.3)
    check(done()[before:] == ["down Enter", "up Enter"], "an editor with AI chats in it gets it too")
    app.write("front.txt", "claude")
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
    check(not shows(OFFER) and shows(LAYOUT) and layouts() == (5, VIBE), "a layout in use is not offered again")
    window.pick(0, "Keyboard: Copy")
    check(within(5, lambda: chosen("Left")["Action"] == "copy"), "a choice from the list of all the others is stored")
    check(in_force() == ["Something else"] and layouts() == (6, CUSTOM) and window.caps()[0] == "Left key: Copy",
          "it is something else, in a layout of the user's own")
    user32.SendMessageW(window.dialog, WM_ACTIVATE, 1, 0)
    check(within(5, lambda: app.sends(LEFT) == layer(0, 0x70)),
          "the keypad sends no plain key while the page is in front")
    check(within(5, lambda: press(process, LEFT) or window.text(KEY_HINT) == "That was the left key."),
          "so that one too is shown")
    user32.SendMessageW(window.dialog, WM_ACTIVATEAPP, 0, 0)
    check(within(5, lambda: app.sends(LEFT) == layer(1, 0x06)), "and sends it again with another app in front")
    # As the arrow keys, Enter and Esc do in the open list.
    box = window.item(KEY_OTHER)
    for key, action, what in ((0x1B, "copy", "leaving the open list with Esc changes nothing"),
                              (0x0D, "paste", "Enter takes what is marked in it")):
        user32.SendMessageW(box, CB_SHOWDROPDOWN, 1, 0)
        user32.SendMessageW(box, WM_KEYDOWN, 0x28, 1)
        time.sleep(0.8)
        check(chosen("Left")["Action"] == "copy", "moving in the open list chooses nothing yet")
        user32.SendMessageW(box, WM_KEYDOWN, key, 1)
        check(within(3, lambda: chosen("Left")["Action"] == action), what)
        time.sleep(0.3)
    window.pick(0, "Keyboard: Copy")
    check(within(5, lambda: chosen("Left")["Action"] == "copy"), "and it can be chosen back")
    window.pick(3, "Keyboard: Enter")
    check(within(5, lambda: "have not read" in window.text(KEY_WARNING)), "Enter comes with its warning")
    window.select(0)
    old = selected()
    window.pick(0, "Keyboard: A shortcut of your own")
    dialog = details("an action that needs a shortcut asks for it")
    push(dialog, IDCANCEL)
    check(gone() and within(5, lambda: selected() == old) and chosen("Left")["Action"] == "copy",
          "cancelling puts the old choice back")
    window.pick(0, "Keyboard: A shortcut of your own")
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
    check(within(3, lambda: window.caps()[0] == "Left key: A shortcut of your own: Ctrl+Esc"),
          "and the picture says which")

    window.pick(0, "AI: Open an AI app")
    dialog = details("an action for one AI app asks which")
    names = user32.GetDlgItem(dialog, TOOL_CHOICE)
    check(user32.SendMessageW(names, CB_GETCOUNT, 0, 0) == 2 and read(dialog, TOOL_CHOICE) == "Claude",
          "of all there are, with the first marked")
    user32.SendMessageW(names, CB_SETCURSEL, 1, 0)
    push(dialog, IDOK)
    check(gone() and within(5, lambda: chosen("Left") == {"Action": "ai-open", "Value": "codex", "Value2": ""}),
          "and the one chosen is stored")
    check(within(3, lambda: window.text(KEY_OTHER) == "AI: Open an AI app: Codex"
                 and window.caps()[0] == "Left key: Open an AI app: Codex"), "and shown on the page")
    window.click(KEY_MORE)
    dialog = details("its details can be opened again")
    check(read(dialog, TOOL_CHOICE) == "Codex", "and show that one")
    user32.SendMessageW(user32.GetDlgItem(dialog, TOOL_CHOICE), CB_SETCURSEL, 0, 0)
    push(dialog, IDOK)
    check(gone() and within(3, lambda: window.text(KEY_OTHER) == "AI: Open an AI app: Claude"),
          "the page follows a change there")
    window.pick(0, "Keyboard: Copy")
    check(within(5, lambda: chosen("Left")["Action"] == "copy"), "another action takes its place")
    window.pick(0, "AI: Open an AI app")
    details("whose name in the list is the plain one again")
    push(window.dialogs()[1][0], IDCANCEL)
    check(gone(), "and closed")

    window.pick(4, "Keyboard: Two shortcuts of your own")
    dialog = details("the dial's own shortcuts are asked for")
    put(dialog, SHORTCUT, "Ctrl+Minus")
    put(dialog, SHORTCUT + 1, "Ctrl+Plus")
    push(dialog, IDOK)
    check(gone() and within(5, lambda: chosen("Turn") ==
                            {"Action": "shortcuts", "Value": "Ctrl+Minus", "Value2": "Ctrl+Plus"}), "both are stored")

    window.pick(3, "Open: An app, file, folder or web page")
    dialog = details("something to open is asked for")
    put(dialog, TARGET, "javascript:x")
    push(dialog, IDOK)
    time.sleep(0.3)
    check(window.dialogs()[1] and "https://" in read(dialog, DETAIL_PROBLEM), "another kind of address is refused")
    put(dialog, TARGET, "https://example.com/")
    push(dialog, IDOK)
    check(gone() and within(5, lambda: chosen("Press")["Value"] == "https://example.com/"), "a web page is stored")

    window.select(1)
    window.click(KEY_MORE)
    dialog = details("the details of dictation open")
    asked = Dialog(window, dialog)
    check(asked.choices(TOOL_CHOICE) == ["Claude Code", "Codex"] and asked.text(TOOL_CHOICE) == "Claude Code"
          and [asked.text(SHORTCUT + i) for i in range(2)] == ["RightCtrl", "Space"],
          "with the tools there are, and the shortcuts of the first: in its app and in a terminal")
    check("Dictate anywhere" in asked.text(DICTATION_NOTE) and "/voice" in asked.text(DICTATION_NOTE),
          "and what to turn on in it")
    asked.choose(TOOL_CHOICE, "Codex")
    check(asked.text(SHORTCUT) == "Ctrl+Shift+D" and not asked.shows(SHORTCUT + 1)
          and "Dictate anywhere" not in asked.text(DICTATION_NOTE),
          "another tool shows its own, without the box it lacks")
    asked.choose(TOOL_CHOICE, "Claude Code")
    asked.put(SHORTCUT, "Ctrl+A+B")
    asked.push(IDOK)
    time.sleep(0.3)
    check(window.dialogs()[1] and "only one key" in asked.text(DETAIL_PROBLEM),
          "Claude is refused what the keypad cannot send")
    asked.put(SHORTCUT, "RightCtrl")
    asked.choose(TOOL_CHOICE, "Codex")
    asked.put(SHORTCUT, "Enter")
    asked.choose(TOOL_CHOICE, "Claude Code")
    asked.put(SHORTCUT + 1, "F9")
    asked.push(IDOK)
    time.sleep(0.3)
    check(window.dialogs()[1] and "Enter" in asked.text(DETAIL_PROBLEM), "dictation refuses Enter")
    check(asked.text(TOOL_CHOICE) == "Codex" and asked.text(SHORTCUT) == "Enter", "and shows whose shortcut that is")
    asked.push(IDCANCEL)
    check(gone() and "F9" not in json.dumps(config_of(app)), "cancelling drops what was typed for every tool")

    window.click(KEY_MORE)
    asked = window.ask("they open again")
    check([asked.text(SHORTCUT + i) for i in range(2)] == ["RightCtrl", "Space"], "as they were")
    asked.put(SHORTCUT + 1, "F9")
    asked.choose(TOOL_CHOICE, "Codex")
    asked.put(SHORTCUT, "Ctrl+Shift+M")
    asked.choose(TOOL_CHOICE, "Claude Code")
    check(asked.text(SHORTCUT + 1) == "F9", "what was typed for a tool is still there after looking at another")
    check(asked.choices(WHERE)[2:] == ["Go to Claude", "Go to Codex"], "either app can be gone to")
    asked.choose(WHERE, "Go to Claude")
    asked.push(IDOK)
    changed = {"Apps": {"codex": "Ctrl+Shift+M"}, "Terminals": {"claude": "F9"}, "Where": "claude"}
    check(gone() and within(5, lambda: chosen("Dictation") == changed), "OK stores what was changed for both")

    # A whole layout from the list of them.
    window.set_layout(REVIEW)
    check(within(5, lambda: actions() == ["ai-accept", "ai-dictate", "ai-stop", "ai-review", "scroll"])
          and chosen("Dictation") == changed and layouts() == (5, REVIEW),
          "Review chats changes the dial press and keeps the dictation settings")
    check(window.caps()[3] == "Dial press: Review chats (open one or choose)", "the dial shows how it chooses")
    window.pick(3, "AI: Review waiting chats")
    check(within(5, lambda: actions()[3] == "ai-review-waiting" and layouts() == (6, CUSTOM)),
          "the dial can focus on waiting chats")
    window.set_layout("Multi-agent")
    check(within(5, lambda: actions() == ["ai-slot-a", "ai-slot-b", "ai-stop", "ai-choose", "scroll"])
          and chosen("Dictation") == changed and layouts() == (5, "Multi-agent")
          and "pin a chat" in window.text(KEY_WARNING),
          "Multi-agent changes both keys and the dial while keeping dictation settings")
    window.set_layout(SESSIONS)
    check(within(5, lambda: actions() == ["ai-attention", "ai-dictate", "ai-stop", "media-mute", "volume"])
          and chosen("Dictation") == changed, "another layout takes the place of all five, and keeps the dictation settings")
    check(within(3, lambda: layouts() == (5, SESSIONS)), "the user's own is no longer in the list")
    window.set_layout(OWN_KEYS)
    check(within(5, lambda: actions() == ["own"] * 5) and within(5, lambda: assigned() is False),
          "the user's own keys are brought back")
    check(chosen("Dictation") == changed, "which keeps the dictation settings too")
    check(not shows(OFFER) and shows(LAYOUT) and layouts() == (5, OWN_KEYS),
          "and nothing is offered in the middle of that")

    keys = os.path.join(app.data, "keys.json")
    os.remove(keys)
    os.mkdir(keys)  # it can be neither read nor written now
    window.set_layout(VIBE)
    check(within(8, lambda: "keys.json" in window.text(PROBLEM)), "a problem with the keys is shown in the window")
    window.set_layout(OWN_KEYS)
    check(within(5, lambda: actions() == ["own"] * 5), "and the layout can be left again")
    os.rmdir(keys)
    window.pick(0, "Keyboard: A shortcut of your own")
    details("a question that is left open")
    check(app.run("--quit") == 0 and process.wait(10) == 0, "--quit ends the app all the same")
    check(chosen("Left")["Action"] == "own", "and nothing was chosen")


def list_tests(app, started):
    """The list of tools as it is with the two there are, and the About box."""
    process = app.start()
    started.append(process)
    window = Window(process)
    window.open()
    window.turn_to(TOOLS_PAGE)
    check([name for name, _ in window.tools()] == ["Claude Code", "Codex"],
          "the tools are listed by name, though none of them is installed here")
    check(all(window.seen(ident + BUTTON) for _, ident in window.tools()) and not scrolls(window),
          "all of the list is seen, with no scroll bar")
    check(window.text(CODEX_BUTTON + CANNOT - BUTTON) == 'Cannot report "Failed"', "what one cannot report is under it")
    window.click(CODEX_BUTTON)
    note = window.ask("connecting shows its note")
    check(note.shows(MESSAGE_OTHER) and note.text(MESSAGE_OTHER) == "Open Codex", "with a button that opens Codex")
    check(window.focus() == IDOK, "though Enter only closes it")
    window.key(VK_TAB)
    check(within(3, lambda: window.focus() == MESSAGE_OTHER), "Tab goes to the other button")
    window.key(VK_TAB)
    check(within(3, lambda: window.focus() == IDOK), "and back")
    buttons_apart(note)
    for scale in other_scales(note.handle):
        there = work_area(user32.MonitorFromWindow(wintypes.HWND(note.handle), 2))
        place = rect(note.handle)
        check((place.left, place.top) == (there.left + 20, there.top), "at %d %% it stays where it was put" % scale)
        buttons_apart(note)
    note.close()
    check(within(5, lambda: window.text(CODEX_BUTTON) == "Disconnect"), "and the button now disconnects")
    trust_tests(app, window)
    check([name for name, _ in window.tools()] == ["Claude Code", "Codex"], "the order stays while the window is open")
    window.close()
    window.open()
    window.turn_to(TOOLS_PAGE)
    check([name for name, _ in window.tools()] == ["Codex", "Claude Code"], "a connected tool is first the next time")
    with open(os.path.join(app.codex, "hooks.json"), encoding="utf-8") as f:
        check("tapalight-hook" in f.read(), "it is the right one that was connected")
    window.click(CODEX_BUTTON)
    check(within(5, lambda: window.text(CODEX_BUTTON) == "Connect"), "and it can be disconnected")

    message_place_tests(window)
    about_tests(app, window)
    user32.SendMessageW(window.item(TABS), TCM_SETCURFOCUS, 1, 0)
    check(user32.IsWindowVisible(window.item(ABOUT)) and not user32.IsWindowVisible(window.list()),
          "About is on every page, the list on one")
    window.click(ABOUT)
    window.ask("a box that is left open")
    check(app.run("--quit") == 0 and process.wait(10) == 0, "--quit ends the app all the same")


def buttons_apart(note):
    """Both buttons of a message are whole, within it, and beside each other."""
    other, ok, whole = rect(note.item(MESSAGE_OTHER)), rect(note.item(IDOK)), rect(note.handle)
    check(whole.left < other.left and other.right < ok.left and ok.right < whole.right and other.top == ok.top
          and ok.bottom < whole.bottom, "its two buttons are side by side")


def trust_tests(app, window):
    """Codex is connected and has not been told to trust the hooks. The row says so until it has."""
    state, under = CODEX_BUTTON + STATE - BUTTON, CODEX_BUTTON + CANNOT - BUTTON
    waiting, config = "Waiting for you to trust it in Codex", os.path.join(app.codex, "config.toml")

    def says(row, below):
        return within(8, lambda: window.text(state) == row and window.text(under) == below)

    check(not app.done(), "closing the message opens nothing")
    where = "In Codex: Settings > Hooks, or /hooks in a terminal"
    check(says(waiting, where), "the row says that Codex waits for its user, and where")
    check(whole_text(window.item(state)) and whole_text(window.item(under)), "all of both lines is seen")
    for scale in other_scales(window.dialog):
        check(whole_text(window.item(state)) and whole_text(window.item(under)), "and at %d %% too" % scale)

    window.click(CODEX_BUTTON)
    check(says("Not connected", 'Cannot report "Failed"'), "disconnected it waits for nobody")
    with open(config, "w", encoding="utf-8") as f:
        f.write('model = "some"\n')
    before = os.stat(config).st_mtime_ns
    window.click(CODEX_BUTTON)
    note = window.ask("connected again")
    note.push(MESSAGE_OTHER)
    check(note.gone() and within(3, lambda: app.done() == ["link codex://threads/new"]), "its button opens Codex, once")
    check(says(waiting, where), "and Codex is waited for as before")
    with open(config, encoding="utf-8") as f:
        check(f.read() == 'model = "some"\n' and os.stat(config).st_mtime_ns == before,
              "nothing was written to the settings Codex had")

    # As Codex writes it down when its user trusts them.
    hooks = os.path.join(app.codex, "hooks.json")
    with open(hooks, encoding="utf-8") as f:
        events = json.load(f)["hooks"]
    tables = ["[hooks.state.'%s:%s:%d:0']\ntrusted_hash = \"sha256:00\"\n" % (
        hooks, re.sub("(?<!^)([A-Z])", r"_\1", event).lower(), len(groups) - 1) for event, groups in events.items()]
    check(len(tables) == 10, "there are ten hooks to trust")

    def trusted(some):
        with open(config, "w", encoding="utf-8") as f:
            f.write("\n".join(some))

    quiet = ("Connected, nothing heard yet", 'Cannot report "Failed"')
    trusted(tables)
    check(says(*quiet), "once Codex has them all as trusted, the row says so by itself")
    trusted(tables[1:])
    check(says(waiting, where), "and it waits again if one is not")
    trusted([table for table in tables if ":session_end:" not in table and ":interrupt:" not in table])
    check(says(*quiet), "but not for the two that an older Codex does not know")
    trusted(tables)
    before, listing = os.stat(config).st_mtime_ns, sorted(os.listdir(app.codex))
    window.click(CODEX_BUTTON)
    check(says("Not connected", 'Cannot report "Failed"'), "disconnected with the trust still written down")
    window.click(CODEX_BUTTON)
    note = window.ask("and connected again")
    check(not note.shows(MESSAGE_OTHER) and "Waiting" not in note.text(MESSAGE_TEXT)
          and "asks you to review" in note.text(MESSAGE_TEXT), "the message does not say that a step is left")
    note.close()
    check(note.gone() and says(*quiet), "nor does the row")
    with open(config, encoding="utf-8") as f:
        check(f.read() == "\n".join(tables) and os.stat(config).st_mtime_ns == before,
              "Codex's record was only ever read")
    check([name for name in sorted(os.listdir(app.codex)) if "config" in name] == ["config.toml"]
          and set(listing) <= set(os.listdir(app.codex)), "and nothing was put beside it")
    os.remove(config)
    check(says(waiting, where), "without that record it waits")
    window.click(CODEX_BUTTON)
    check(says("Not connected", 'Cannot report "Failed"'), "disconnected once more")
    os.mkdir(config)  # a folder in its place cannot be read as a file
    window.click(CODEX_BUTTON)
    note = window.ask("connected while the record cannot be read")
    check(note.shows(MESSAGE_OTHER) and "One step is left" in note.text(MESSAGE_TEXT), "the message gives the steps")
    note.close()
    check(note.gone() and says(*quiet), "though the row claims nothing")
    os.rmdir(config)
    check(says(waiting, where), "until the record can be looked for again")
    app.send("SessionStart", "codex")
    check(within(8, lambda: window.text(state).startswith("Connected, last event"))
          and window.text(under) == 'Cannot report "Failed"', "but not for one that is heard from")
    app.send("SessionEnd", "codex")
    with open(hooks, encoding="utf-8") as f:
        check(json.load(f)["hooks"] == events and not os.path.exists(config), "the hooks stand as they did")


def whole_text(control):
    """Whether a line of text is as wide as its place, or less, so that no end of it is cut off."""
    gdi32.GetTextExtentPoint32W.argtypes = [wintypes.HANDLE, wintypes.LPCWSTR, ctypes.c_int, ctypes.c_void_p]
    text, size = text_of(control), wintypes.SIZE()
    # The window's own font, made again: a handle of another program's cannot be used here.
    gdi32.CreateFontW.restype = wintypes.HANDLE
    font = gdi32.CreateFontW(-round(9 * dpi_of(control) / 72), 0, 0, 0, 400, 0, 0, 0, 1, 0, 0, 0, 0, "Segoe UI")
    dc = gdi32.CreateCompatibleDC(None)
    before = gdi32.SelectObject(dc, font)
    gdi32.GetTextExtentPoint32W(dc, text, len(text), ctypes.byref(size))
    gdi32.SelectObject(dc, before)
    gdi32.DeleteObject(font)
    gdi32.DeleteDC(dc)
    place = rect(control)
    if size.cx > place.right - place.left:
        print("--  %d pixels for %d of \"%s\"" % (place.right - place.left, size.cx, text), flush=True)
    return bool(text) and size.cx <= place.right - place.left


def message_place_tests(window):
    """A message is on the screen of its window, also of one that reaches over to the next. A wrong one shows only
    where Windows' text is large and two screens are side by side."""
    before = rect(window.dialog)
    for monitor in monitors():
        area, wide = work_area(monitor), rect(window.dialog).right - rect(window.dialog).left
        move(window.dialog, area.right - wide * 6 // 10, area.top + 20)
        there = work_area(user32.MonitorFromWindow(wintypes.HWND(window.dialog), 2))
        window.click(CODEX_BUTTON)
        note = window.ask("a message over a window at the edge of a screen")
        place = rect(note.handle)
        check(abs(place.left + place.right - there.left - there.right) < 8
              and abs(place.top + place.bottom - there.top - there.bottom) < 8, "is in the middle of that screen")
        note.close()
        check(note.gone() and within(5, lambda: window.text(CODEX_BUTTON) == "Disconnect"), "and closes")
        window.click(CODEX_BUTTON)
        check(within(5, lambda: window.text(CODEX_BUTTON) == "Connect"), "disconnected again")
    move(window.dialog, before.left, before.top)


def about_tests(app, window):
    before = len(app.done())
    window.click(ABOUT)
    about = window.ask("About opens")
    version = file_version(app.exe)
    check(version and about.text(ABOUT_NAME) == "Tapalight " + version,
          "with the version of the program's file: %s" % version)
    links = ((SOURCE_LINK, "https://github.com/an1uk/tapalight"), (SUPPORT_LINK, "https://ko-fi.com/an1uk"))
    for ident, address in links:
        user32.SendMessageW(about.handle, WM_NEXTDLGCTL, about.item(ident), 1)
        window.key(VK_RETURN)
        check(within(3, lambda: app.done()[before:] == ["open " + address]), "Enter on a link opens " + address)
        before += 1
    check(window.dialogs()[1] == [about.handle], "and leaves the box open")

    def icon_fits():
        picture = rect(about.item(ABOUT_ICON))
        icon = user32.SendMessageW(about.item(ABOUT_ICON), STM_GETICON, 0, 0)
        return icon_height(icon) == picture.bottom - picture.top

    check(icon_fits(), "its icon is as high as its place")
    for scale in other_scales(about.handle):
        check(icon_fits(), "and at %d %% too" % scale)
    user32.SendMessageW(about.handle, WM_NEXTDLGCTL, about.item(SOURCE_LINK), 1)
    window.key(VK_TAB)
    check(within(3, lambda: window.focus() == SUPPORT_LINK), "Tab goes from one link to the other")
    window.key(VK_TAB)
    check(within(3, lambda: window.focus() == IDCANCEL), "and on to Close")
    window.key(VK_RETURN)
    check(about.gone(), "which closes it")


def icon_height(icon):
    class IconInfo(ctypes.Structure):
        _fields_ = [("icon", wintypes.BOOL), ("x", wintypes.DWORD), ("y", wintypes.DWORD),
                    ("mask", wintypes.HANDLE), ("colour", wintypes.HANDLE)]

    gdi32, info, sizes = ctypes.WinDLL("gdi32"), IconInfo(), (ctypes.c_long * 8)()
    if not user32.GetIconInfo(icon, ctypes.byref(info)):
        return None
    gdi32.GetObjectW(wintypes.HANDLE(info.colour), 32, sizes)
    for bitmap in (info.mask, info.colour):
        gdi32.DeleteObject(wintypes.HANDLE(bitmap))
    return sizes[2]


def file_version(path):
    """The product version in a program's own properties."""
    version = ctypes.WinDLL("version")
    size = version.GetFileVersionInfoSizeW(path, None)
    data, value, length = ctypes.create_string_buffer(size or 1), ctypes.c_wchar_p(), wintypes.UINT()
    if not size or not version.GetFileVersionInfoW(path, 0, size, data) or not version.VerQueryValueW(
            data, "\\StringFileInfo\\080904B0\\ProductVersion", ctypes.byref(value), ctypes.byref(length)):
        return None
    return value.value


def scrolls(window):
    return bool(user32.GetWindowLongW(wintypes.HWND(window.list()), -16) & 0x00200000)  # WS_VSCROLL


def many_tests(app, started):
    """The window and its dialogs with 20 tools."""
    process = app.start()
    started.append(process)
    window = Window(process)
    window.open()
    window.turn_to(TOOLS_PAGE)
    names = [name for name, _ in window.tools()]
    check(len(names) == 20 and names == sorted(names, key=str.lower), "20 tools are listed by name")
    whole, height = rect(window.dialog), rect(window.list()).bottom - rect(window.list()).top
    row = rect(window.item(window.tools()[1][1])).top - rect(window.item(window.tools()[0][1])).top
    shown = sum(window.seen(ident + BUTTON) for _, ident in window.tools())
    check(scrolls(window) and 3 * row < height and 4 <= shown < 20,
          "the list has a scroll bar and shows some of them (%d)" % shown)
    scale = user32.GetDpiForWindow(wintypes.HWND(window.dialog)) / 96
    check(whole.bottom - whole.top <= 1080 * min(scale, 1), "the window fits a screen 1080 pixels high (at %d %%: %d)"
          % (scale * 100, whole.bottom - whole.top))

    # By keyboard: each button in turn, seen when it has the focus, and out at the end.
    order = [ident + BUTTON for _, ident in window.tools()]
    user32.SendMessageW(window.dialog, WM_NEXTDLGCTL, window.item(order[0]), 1)
    for key, idents in ((VK_TAB, order), (VK_UP, order[::-1]), (VK_DOWN, order)):
        for ident in idents:
            if not within(3, lambda: window.focus() == ident and window.seen(ident)):
                fail("key %d did not bring the focus to %s, seen" % (key, window.text(ident - BUTTON)))
            if ident != idents[-1]:
                window.key(key)
    check(True, "Tab and the arrow keys reach every row, which is then seen")
    for key, ident, what in ((VK_HOME, order[0], "Home"), (VK_NEXT, order[4], "Page Down"), (VK_END, order[-1], "End"),
                             (VK_PRIOR, order[-5], "Page Up"), (VK_END, order[-1], "End again")):
        window.key(key)
        check(within(3, lambda: window.focus() == ident and window.seen(ident)), what + " goes where it says")
    window.key(VK_TAB)
    check(within(3, lambda: window.focus() in (STARTUP, PROBLEM)), "and Tab leaves the list at its end")

    first, last = order[0], order[-1]
    scale_tests(window, order)
    user32.SendMessageW(window.list(), WM_VSCROLL, SB_TOP, 0)
    check(window.seen(first) and not window.seen(last), "the scroll bar goes to the top")
    for _ in range(40):
        user32.SendMessageW(window.item(last), WM_MOUSEWHEEL, ctypes.c_size_t(-120 << 16).value, 0)
    check(window.seen(last) and not window.seen(first), "and the wheel to the end")

    # The last one, while scrolled.
    user32.SendMessageW(window.dialog, WM_NEXTDLGCTL, window.item(last), 1)
    place = rect(window.item(last)).top
    window.key(VK_RETURN)
    window.ask("Enter on the last of 20 connects it").close()
    check(within(5, lambda: window.text(last) == "Disconnect" and not window.dialogs()[1]), "and says so")
    check(within(3, lambda: window.focus() == last), "the focus stays")
    check(rect(window.item(last)).top == place and [n for n, _ in window.tools()] == names,
          "and so do its place and the order")
    check(sorted(os.listdir(app.many)) == ["rowan.json"], "only its own settings were touched")
    window.click(first)
    window.ask("the first can be connected too").close()
    check(within(5, lambda: window.text(first) == "Disconnect"), "though it is out of sight")
    window.close()
    window.open()
    window.turn_to(TOOLS_PAGE)
    check([name for name, _ in window.tools()][:3] == ["Aspen", "Rowan", "Birch CLI"],
          "both come first the next time, then the others by name")
    user32.SendMessageW(window.dialog, WM_NEXTDLGCTL, window.item(last), 1)
    window.key(VK_RETURN)
    check(within(5, lambda: window.text(last) == "Connect") and not window.dialogs()[1], "it can be disconnected")
    about_tests(app, window)

    with open(os.path.join(app.many, "quince.json"), "w", encoding="utf-8") as f:
        f.write("not json tapalight-hook")
    check(within(8, lambda: "Quince: " in window.text(PROBLEM)), "a problem of one of many is listed by its name")
    many_dialog_tests(app, window)
    window.close()
    check(app.run("--quit") == 0 and process.wait(10) == 0, "--quit ends the copy with 20 tools")


def scale_tests(window, order):
    """The list and the height of the window as it goes to a monitor of another scale and back."""
    def top_row():
        return next(ident for ident in order if rect(window.item(ident)).bottom > rect(window.list()).top)

    height = rect(window.dialog).bottom - rect(window.dialog).top
    check(fits(window.dialog), "the window fits above the taskbar")
    user32.SendMessageW(window.dialog, WM_NEXTDLGCTL, window.item(order[-1]), 1)
    for scale in other_scales(window.dialog):
        check(window.focus() == order[-1] and window.seen(order[-1]), "at %d %% the row with the focus is still seen" % scale)
        check(fits(window.dialog), "and the window fits there")
    user32.SendMessageW(window.dialog, WM_NEXTDLGCTL, window.item(order[9]), 1)
    row = top_row()
    for scale in other_scales(window.dialog):
        check(top_row() == row and window.seen(order[9]), "at %d %% the list shows the same rows" % scale)
    check(top_row() == row and rect(window.dialog).bottom - rect(window.dialog).top == height,
          "and all is as it was once it is back")


def many_dialog_tests(app, window):
    user32.SendMessageW(window.item(TABS), TCM_SETCURFOCUS, 1, 0)

    dogwood = "Dogwood Assistant for Very Large Projects"
    window.pick(0, "AI: Open an AI app")
    asked = window.ask("which AI app to open is asked")
    check(asked.choices(TOOL_CHOICE) == ["Aspen", "Claude", "Codex", dogwood, "Elder", "Ivy", "Kauri", "Larch", "Rowan",
                                         "Studio (Gorse for Studio)", "Studio (Hazel for Studio)"],
          "of the tools that have one, those that share one told apart")
    asked.choose(TOOL_CHOICE, "Studio (Hazel for Studio)")
    asked.push(IDOK)
    check(asked.gone() and within(5, lambda: config_of(app).get("Keys")), "it can be chosen")
    check(config_of(app)["Keys"]["Left"] == {"Action": "ai-open", "Value": "hazel", "Value2": ""}, "and is stored")
    window.pick(2, "AI: New AI session")
    asked = window.ask("which tool is to have a new session is asked")
    check("Elder" not in asked.choices(TOOL_CHOICE) and "Kauri" not in asked.choices(TOOL_CHOICE)
          and "Ivy" in asked.choices(TOOL_CHOICE), "of those that have a link for it")
    asked.push(IDCANCEL)
    check(asked.gone(), "it can be cancelled")

    window.choose(1, "Dictate (hold to talk)")
    check(within(5, lambda: config_of(app)["Keys"]["Middle"]["Action"] == "ai-dictate"), "dictation is chosen")
    window.click(KEY_MORE)
    asked = window.ask("and its shortcuts can be set up")
    check(asked.choices(TOOL_CHOICE) == ["Aspen", "Cedar Code", "Claude Code", "Codex", dogwood, "Gorse for Studio",
                                         "Hazel for Studio", "Kauri", "Nutmeg", "Rowan"],
          "of the tools that can listen")
    asked.choose(TOOL_CHOICE, "Hazel for Studio")
    asked.put(SHORTCUT, "F6")
    asked.choose(TOOL_CHOICE, "Gorse for Studio")
    check(asked.text(SHORTCUT) == "F6", "two tools of one app have one shortcut for it")
    asked.choose(TOOL_CHOICE, "Cedar Code")
    check(asked.text(SHORTCUT) == "Ctrl+Space" and not asked.shows(SHORTCUT + 1),
          "one with a terminal only has one box")
    asked.put(SHORTCUT, "F9")
    asked.choose(TOOL_CHOICE, "Rowan")
    check([asked.text(SHORTCUT + i) for i in range(2)] == ["F7", "Ctrl+R"] and asked.shows(SHORTCUT + 1)
          and not asked.text(DICTATION_NOTE), "one with both has two, and no notes if it has none")
    asked.put(SHORTCUT, "F10")
    check("Go to Cedar Code" not in asked.choices(WHERE) and "Go to Rowan" in asked.choices(WHERE),
          "only an app can be gone to")
    asked.choose(WHERE, "Go to Rowan")
    asked.push(IDOK)
    check(asked.gone() and within(5, lambda: config_of(app)["Keys"]["Dictation"] ==
                                  {"Apps": {"gorse": "F6", "rowan": "F10"}, "Terminals": {"cedar": "F9"}, "Where": "rowan"}),
          "OK stores what was changed for each")


def theme_tests(app, started):
    """Light and dark, as theme.txt in the test's folder says it is in Windows. This PC's own setting is not read."""
    os.mkdir(app.data)
    app.write("theme.txt", "light")
    lights = ["1040C0", "FF8000", "20C060", "D01050"]  # none of which is the same with its red and blue swapped
    app.write("config.json", json.dumps({"Looks": {name: {"Colour": colour, "Pulse": False} for name, colour in zip(
        ("Running", "Attention", "Done", "Failed"), lights)}}))
    process = app.start()
    started.append(process)
    window = Window(process)
    events = windows(process.pid, "Tapalight.Events")[0]

    colours = ctypes.create_unicode_buffer("ImmersiveColorSet")
    by_colours = (WM_SETTINGCHANGE, 0, ctypes.addressof(colours))
    by_contrast, by_style = (WM_SETTINGCHANGE, SPI_SETHIGHCONTRAST, 0), (WM_THEMECHANGED, 0, 0)

    def tell(setting, how=by_colours):
        """Says to the test copy's own windows that this is now what Windows is set to."""
        app.write("theme.txt", setting)
        for to in [events] + windows(process.pid, "#32770"):
            user32.SendMessageW(to, *how)

    def look(handle):
        time.sleep(0.4)  # Windows fades some changes
        return Picture(handle, process.pid)

    def wrong(handle, dark):
        """What in that window is not as light or dark as it should be, or cannot be read."""
        picture, found = look(handle), []
        whole = [picture.pixels[y * picture.width:(y + 1) * picture.width] for y in range(picture.height)]
        if (lightness(ground(whole)) < 0.1) != dark:
            found.append("the window")
        picker = any(class_of(c) == "Static" and user32.GetDlgCtrlID(c) == 0x2C6 for c in children(handle))
        for control in children(handle):
            kind, ident, rows = class_of(control), user32.GetDlgCtrlID(control), picture.part(control)
            if not rows or not rows[0] or COLOUR <= ident < COLOUR + 4 or ident == ABOUT_ICON or \
                    picker and kind == "Static":
                continue
            what = "%s %d %r" % (kind, ident, text_of(control)[:30])
            colour = ground(rows)
            if (lightness(colour) < 0.1) != dark:
                found.append(what + " has the wrong background, %06X" % colour)
            elif dark and kind in ("Static", "Button", "Edit", "ComboBox", "SysLink") and text_of(control).strip():
                inner = [row[4:-4] for row in rows[3:-3]] if kind != "Static" else rows
                best = max(contrast(colour, p) for row in inner for p in row)
                if best < (4.5 if user32.IsWindowEnabled(control) else 3):
                    found.append(what + " cannot be read, %.1f" % best)
            if dark and kind in ("Edit", "ComboBox") or dark and kind == "Button" and "&" not in text_of(control):
                outside = ground(whole)
                # Along the middle of the left side, not at one point of it: the edge of a key that is only
                # offered is dashed, 18 pixels of it and then 6 of none, and where those fall goes by the scale.
                middle, reach = len(rows) // 2, min(12, len(rows) // 4)
                edge = max(contrast(outside, p) for row in rows[middle - reach:middle + reach + 1]
                           for p in row[:len(rows[0]) // 8 + 4])
                if edge < 3:
                    found.append(what + " has no edge to be seen, %.1f" % edge)
        return found

    # Both look again for a while: the real mouse may be over the window, or another one come to the front.
    def is_as(handle, dark, what):
        if not within(4, lambda: not wrong(handle, dark)):
            fail(what + ": " + "; ".join(wrong(handle, dark)))
        check(True, what)

    def same(handle, picture):
        return within(4, lambda: look(handle).differs(picture) < 0.005)

    def settles(handle, picture, setting, how=by_colours):
        """Whether the window comes to look like that picture: if not, it is told the setting once more, as the
        real mouse or another window coming to the front can spoil a picture on a PC that is in use."""
        if same(handle, picture):
            return True
        print("--  a picture differed; told \"%s\" again" % setting, flush=True)
        tell(setting, how)
        return same(handle, picture)

    def boxes():
        """Each window there is, by name, open while it is this generator's turn."""
        user32.SendMessageW(window.item(TABS), TCM_SETCURFOCUS, 0, 0)
        yield "the lights page", window.dialog
        hooks = os.path.join(app.codex, "hooks.json")
        with open(hooks, "w", encoding="utf-8") as f:
            f.write("not json tapalight-hook")
        check(within(8, lambda: user32.IsWindowVisible(window.item(PROBLEM))), "a problem is shown")
        yield "the page with a problem", window.dialog
        os.remove(hooks)
        check(within(8, lambda: not user32.IsWindowVisible(window.item(PROBLEM))), "and is gone")
        for name, button in (("About", ABOUT), ("the colour dialog", PICK_COLOUR), ("a message", CLAUDE_BUTTON),
                             ("a message with two buttons", CODEX_BUTTON)):
            if button == PICK_COLOUR:
                user32.PostMessageW(window.dialog, WM_COMMAND, PICK_COLOUR, 0)
                asked = window.ask(name + " opens")
                yield name, asked.handle
                asked.close()
                check(asked.gone(), "and closes")
                continue
            if button == CLAUDE_BUTTON:
                window.turn_to(TOOLS_PAGE)
                yield "the AI tools page", window.dialog
            window.click(button)
            asked = window.ask(name + " opens")
            yield name, asked.handle
            asked.close()
            check(asked.gone(), "and closes")
        check(within(5, lambda: window.text(CLAUDE_BUTTON) == "Disconnect"), "the message had come with connecting")
        window.click(CLAUDE_BUTTON)  # disconnects again
        check(within(5, lambda: window.text(CLAUDE_BUTTON) == "Connect"), "and it disconnects again")
        window.click(CODEX_BUTTON)
        check(within(5, lambda: window.text(CODEX_BUTTON) == "Connect"), "and so does the other")
        # The keys page: what is offered when the window opens with every control its own, then a layout in use.
        window.close()
        window.open()
        window.turn_to(KEYS_PAGE)
        check(user32.IsWindowVisible(window.item(USE_LAYOUT)), "a layout is offered")
        yield "the keys page with its offer", window.dialog
        window.click(USE_LAYOUT)
        check(within(5, lambda: user32.IsWindowVisible(window.item(LAYOUT)) and window.text(LAYOUT) == VIBE
                     and app.assigned() is True), "and taken")
        yield "the keys page", window.dialog
        for control, name in ((0, "Keyboard: A shortcut of your own"), (4, "Keyboard: Two shortcuts of your own"),
                              (3, "Open: An app, file, folder or web page"), (0, "AI: Open an AI app"),
                              (1, "AI: Dictate (hold to talk)")):
            if control == 1:  # which is in the layout, and asks nothing until its details are wanted
                window.select(control)
                window.click(KEY_MORE)
            else:
                window.pick(control, name)
            asked = window.ask('the details of "%s" open' % name)
            yield name, asked.handle
            asked.push(IDCANCEL)
            check(asked.gone(), "and close")
        window.set_layout(OWN_KEYS)
        check(within(5, lambda: app.assigned() is False), "the keys are given back, to be offered the next time")

    window.open()
    light = {}
    for name, handle in boxes():
        is_as(handle, False, name + " is light")
        light[name] = look(handle)
    tell("dark")
    for name, handle in boxes():
        is_as(handle, True, name + " is dark")
        dark = look(handle)
        titles = [ground([p.pixels[:p.title * p.width]]) for p in (light[name], dark)]
        if titles[0] == titles[1]:
            print("--  not checked: its title bar, which has a colour of its own on this PC")
        else:
            check(lightness(titles[1]) < 0.1, "and so is its title bar")
        tell("light")
        check(settles(handle, light[name], "light"), "it is as it was in light once Windows is")
        tell("dark")
        for how in (by_contrast, by_style):
            tell("dark contrast", how)
            check(settles(handle, light[name], "dark contrast", how), "and in high contrast nothing is of our own")
            tell("dark", how)
            check(settles(handle, dark, "dark", how), "and dark again")

    # What the box with the problems, the colours and a key just pressed look like in each.
    def strip():
        """The scroll bar of the box."""
        width = user32.GetSystemMetricsForDpi(2, dpi_of(window.dialog))
        return [row[-width:] for row in look(window.dialog).part(window.item(PROBLEM))]

    def swatches():
        picture, found = look(window.dialog), []
        for i in range(4):
            rows = picture.part(window.item(COLOUR + i))
            high, wide = len(rows) // 3, len(rows[0]) // 3
            found.append("%06X" % ground([row[wide:-wide] for row in rows[high:-high]]))
        return found

    def face():
        """The middle of the right key in the picture, where its words are."""
        rows = Picture(window.dialog, process.pid).part(window.cap(2))
        return [row[len(row) // 6:-(len(row) // 6)] for row in rows[len(rows) // 6:-(len(rows) // 6)]]

    def lit():
        """Its colour just after a press of it, and whether its words can be read on that."""
        user32.SendMessageW(window.dialog, WM_ACTIVATE, 1, 0)
        press(process, RIGHT)
        rows = face()
        return ground(rows), max(contrast(ground(rows), p) for row in rows for p in row) > 4  # in light the system's

    system = user32.GetSysColor(COLOR_HIGHLIGHT)
    highlight = (system & 0xFF) << 16 | system & 0xFF00 | system >> 16
    with open(os.path.join(app.codex, "hooks.json"), "w", encoding="utf-8") as f:
        f.write("not json tapalight-hook")
    window.set_layout(VIBE)
    check(within(5, lambda: app.assigned() is True), "keys are lent")
    for setting, marked in (("light", highlight), ("dark", MARKED)):
        tell(setting)
        user32.SendMessageW(window.item(TABS), TCM_SETCURFOCUS, 1, 0)
        check(within(5, lambda: lit() == (marked, True)), "a key that is pressed stands out, " + setting)
        check(within(5, lambda: ground(face()) != marked), "for a moment")
        user32.SendMessageW(window.item(TABS), TCM_SETCURFOCUS, 0, 0)
        check(within(4, lambda: swatches() == lights), "the colours are those of the lights: %s" % swatches())
        check(within(8, lambda: user32.IsWindowVisible(window.item(PROBLEM))), "a problem is shown")
        check(within(4, lambda: (lightness(ground(strip())) < 0.1) == (setting == "dark")), "with its scroll bar")
    check(within(4, lambda: ground(look(window.dialog).part(window.item(PROBLEM))[:1]) == EDGE), "and its own edge")
    os.remove(os.path.join(app.codex, "hooks.json"))
    user32.SendMessageW(window.item(TABS), TCM_SETCURFOCUS, 1, 0)
    window.set_layout(OWN_KEYS)
    check(within(5, lambda: app.assigned() is False), "the keys are given back")

    # What was typed, chosen and in use stays.
    window.pick(3, "Open: An app, file, folder or web page")
    asked = window.ask("a dialog to type in")
    asked.put(TARGET, "https://example.com/half")
    user32.SendMessageW(asked.handle, WM_NEXTDLGCTL, asked.item(TARGET), 1)
    for setting in ("light", "dark", "light", "dark"):
        tell(setting)
    check(asked.text(TARGET) == "https://example.com/half" and window.focus() == TARGET,
          "what is typed and the focus stay through quick changes")
    is_as(asked.handle, True, "and the dialog ends as Windows does")
    is_as(window.dialog, True, "and the window behind it")
    asked.push(IDCANCEL)
    check(asked.gone(), "it closes")

    # A list that is open.
    box = window.item(KEY_OTHER)
    user32.SendMessageW(box, CB_SHOWDROPDOWN, 1, 0)
    opened = [w for w in windows(process.pid, "ComboLBox") if user32.IsWindowVisible(w)]
    check(len(opened) == 1, "a list opens")
    for setting, dark in (("dark", True), ("light", False), ("dark", True), ("light", False)):
        tell(setting)
        is_as(opened[0], dark, "it is %s" % setting)
        check(user32.IsWindowVisible(opened[0]), "and still open")
    user32.SendMessageW(box, CB_SHOWDROPDOWN, 0, 0)
    is_as(window.dialog, False, "with the list closed all of the window is light")
    tell("dark")

    # The focus mark, as the keyboard brings it.
    user32.SendMessageW(window.item(TABS), TCM_SETCURFOCUS, 0, 0)

    def marks(handle, item, idents):
        user32.SendMessageW(handle, WM_CHANGEUISTATE, 2 | 3 << 16, 0)
        for ident, other, what in idents:
            seen = []
            for control in (other, ident):
                user32.SendMessageW(handle, WM_NEXTDLGCTL, item(control), 1)
                seen.append(look(handle).part(item(ident)))
            marked = sum(contrast(a, b) >= 3 for old, new in zip(*seen) for a, b in zip(old, new))
            check(marked > 20, "the focus is seen on " + what)

    for setting in ("dark", "light"):
        tell(setting)
        marks(window.dialog, window.item, ((TABS, MINUTES, "a tab, " + setting), (STYLE, TABS, "a list of styles"),
                                          (DEFAULTS, TABS, "a button"), (COLOUR, TABS, "a colour")))
        window.turn_to(TOOLS_PAGE)
        marks(window.dialog, window.item, ((CLAUDE_BUTTON, TABS, "a button of the list"),))
        window.turn_to(LIGHTS_PAGE)
        window.click(ABOUT)
        about = window.ask("About opens")
        marks(about.handle, about.item, ((SOURCE_LINK, SUPPORT_LINK, "a link"),))
        about.close()
        check(about.gone(), "and closes")

    # Nothing is left behind by changing, and nothing written.
    tell("dark")
    listing, traffic = sorted(os.listdir(app.data)), app.lines("keypad.txt")
    handle = wintypes.HANDLE(int(process._handle))
    used = [user32.GetGuiResources(handle, kind) for kind in (0, 1)]
    for _ in range(25):
        tell("light")
        tell("dark")
    time.sleep(0.5)
    now = [user32.GetGuiResources(handle, kind) for kind in (0, 1)]
    check(now[0] <= used[0] + 5 and now[1] <= used[1] + 2, "50 changes keep no more in use (%s, %s)" % (used, now))
    check(sorted(os.listdir(app.data)) == listing and app.lines("keypad.txt") == traffic,
          "and write nothing, to the disk or the keypad")

    # A change while no window is open.
    window.close()

    def menu():
        area = work_area(user32.MonitorFromWindow(wintypes.HWND(events), 1))
        user32.PostMessageW(events, TRAY, area.top + 40 << 16 | area.left + 40, WM_CONTEXTMENU | 1 << 16)
        check(within(5, lambda: windows(process.pid, "#32768")), "the tray menu opens")
        whole = look(windows(process.pid, "#32768")[0])
        user32.SendMessageW(events, WM_CANCELMODE, 0, 0)
        check(within(5, lambda: not [w for w in windows(process.pid, "#32768") if user32.IsWindowVisible(w)]),
              "and closes")
        return lightness(ground([whole.pixels]))

    for setting in ("light", "dark", "dark contrast", "dark old", "dark"):
        dark = setting == "dark"
        tell(setting)
        check((menu() < 0.1) == dark, 'and was %s with "%s"' % ("dark" if dark else "light", setting))
        window.open()
        is_as(window.dialog, dark, "as is the window that opens then")
        window.click(COLOUR)
        check(within(5, lambda: windows(process.pid, "#32768")), "a colour opens its menu")
        time.sleep(0.3)
        whole = look(windows(process.pid, "#32768")[0])
        user32.SendMessageW(window.dialog, WM_CANCELMODE, 0, 0)
        check(within(5, lambda: not [w for w in windows(process.pid, "#32768") if user32.IsWindowVisible(w)]),
              "and closes")
        check((lightness(ground([whole.pixels])) < 0.1) == dark, "the menu of colours is as the window is")
        window.close()
    check(app.run("--quit") == 0 and process.wait(10) == 0, "--quit ends the copy used for the theme")


def many_theme_tests(app, started):
    """The list of 20, with its scroll bar and scrolled, in the dark."""
    os.mkdir(app.data)
    app.write("theme.txt", "dark")
    process = app.start()
    started.append(process)
    window = Window(process)
    window.open()
    window.turn_to(TOOLS_PAGE)

    def bar():
        """The strip of the scroll bar."""
        rows = Picture(window.dialog, process.pid).part(window.list())
        return [row[-user32.GetSystemMetricsForDpi(2, dpi_of(window.dialog)):] for row in rows]

    check(scrolls(window) and lightness(ground(bar())) < 0.1, "the scroll bar of the list is dark")
    for _ in range(15):
        user32.SendMessageW(window.list(), WM_MOUSEWHEEL, ctypes.c_size_t(-120 << 16).value, 0)
    time.sleep(0.4)
    picture = Picture(window.dialog, process.pid)
    for name, ident in window.tools():
        if window.seen(ident + BUTTON):
            rows = picture.part(window.item(ident + BUTTON))
            if lightness(ground(rows)) > 0.1 or max(contrast(ground(rows), p) for row in rows for p in row) < 4.5:
                fail("the button of %s is not drawn dark once scrolled" % name)
    check(lightness(ground(picture.part(window.list()))) < 0.1, "and so are the rows after scrolling")
    for scale in other_scales(window.dialog):
        time.sleep(0.4)
        there = Picture(window.dialog, process.pid)
        dark = [lightness(ground(there.part(control))) < 0.1 for control in children(window.dialog)
                if there.part(control) and there.part(control)[0]
                and not COLOUR <= user32.GetDlgCtrlID(control) < COLOUR + 4]
        check(all(dark) and lightness(ground(bar())) < 0.1, "all is dark at %d %% too" % scale)
    window.close()
    check(app.run("--quit") == 0 and process.wait(10) == 0, "--quit ends the dark copy with 20 tools")


def sweep_tests(app, started):
    """The styles of a look in the window, and a sweep as it is written to the pretend keypad: lights.txt in the data
    folder has a line for each write, the light and its first slot."""
    names = {"2": "L", "1": "M", "0": "R", "3": "D"}  # left key, middle key, right key, dial
    dark, done = "0000000000000000", "0000000000ff0000"
    one_way, back, red_sweep = "020005640000ff00", "020005ff0000ff00", "02000564ff000000"

    def written():
        return [tuple(line.strip().lower().split()) for line in app.lines("lights.txt")]

    def letters(lines, lit):
        """A capital for a light given that slot, a small letter for one made dark, ? for anything else."""
        return "".join(names[led] if slot == lit else names[led].lower() if slot == dark else "?" for led, slot in lines)

    def times(count, seconds, start=None):
        """When each of the next lines came, until there are that many more or the time is up."""
        start = len(written()) if start is None else start
        came, end = [], time.monotonic() + seconds
        while len(came) < count and time.monotonic() < end:
            came += [time.monotonic()] * (len(written()) - start - len(came))
            time.sleep(0.01)
        return came, written()[start:]

    process = app.start()
    started.append(process)
    window = Window(process)
    window.open()
    lights = Dialog(window, window.dialog)
    check(all(lights.choices(STYLE + row) == STYLES for row in range(4)), "each status offers the four styles")
    check([window.style(row) for row in range(4)] == ["Solid", "Pulse", "Solid", "Solid"] and not lights.shows(SWEEP_NOTE),
          "the styles are as they were, and nothing is said about sweeps")

    window.set_style(0, "Sweep")
    check(within(5, lambda: config_of(app)["Looks"]["Running"] == {"Colour": "0000FF", "Pulse": True, "Style": "Sweep"}),
          "Sweep is stored as a style, and as a pulse for 0.4")
    check(within(2, lambda: lights.shows(SWEEP_NOTE)) and window.style(0) == "Sweep", "and the note about sweeps shows")
    came, lines = [], []

    def sent():
        nonlocal came, lines
        count = len(written())
        app.send("UserPromptSubmit")
        came, lines = times(8, 6, count)

    sent()
    check(letters(lines, one_way) == "lmrdLMRD", "a sweep makes the lights dark, then starts them from the left (%s)"
          % letters(lines, one_way))
    gaps = [b - a for a, b in zip(came[4:], came[5:])]
    check(all(0.3 < gap < 0.75 for gap in gaps), "about 0.44 s apart (%s)" % ", ".join("%.2f" % gap for gap in gaps))
    count = len(written())
    time.sleep(3)
    check(len(written()) == count and process.poll() is None, "and then nothing more is written")

    count = len(written())
    window.set_style(0, "Sweep there and back")
    came, lines = times(14, 14, count)
    check(config_of(app)["Looks"]["Running"]["Style"] == "SweepBack", "there and back is stored")
    check(letters(lines, back)[:14] == "lmrdLMRlDmRMdL", "there and back pulses each in turn and puts it out after (%s)"
          % letters(lines, back))
    count = len(written())
    time.sleep(3)
    more = len(written()) - count
    check(4 <= more <= 11, "and goes on at two or three writes a second (%d in 3 s)" % more)

    app.send("Stop")
    check(within(5, lambda: [slot for _, slot in written()[-4:]] == [done] * 4), "a steady look ends it on every light")
    count = len(written())
    time.sleep(2)
    check(len(written()) == count, "and no light of the sweep comes after it")

    window.set_style(3, "Sweep")
    check(within(5, lambda: config_of(app)["Looks"]["Failed"]["Style"] == "Sweep"), "another status can sweep")
    count = len(written())
    window.click(TRY + 3)
    check(within(5, lambda: letters(written()[count:], red_sweep) == "lmrdLMRD"), "Try shows its sweep")
    time.sleep(4)
    check(len(written()) == count + 8, "which is still showing after 4 s")
    check(within(6, lambda: [slot for _, slot in written()[-4:]] == [done] * 4) and len(written()) == count + 12,
          "and after 8 s the status is back")

    # The colours: a menu of those with a name, and the colour dialog for any other.
    def menu_texts():
        menu = user32.SendMessageW(windows(process.pid, "#32768")[0], MN_GETHMENU, 0, 0)
        texts = []
        for place in range(user32.GetMenuItemCount(ctypes.c_void_p(menu))):
            buffer = ctypes.create_unicode_buffer(64)
            user32.GetMenuStringW(ctypes.c_void_p(menu), place, buffer, 64, 0x400)
            ticked = user32.GetMenuState(ctypes.c_void_p(menu), place, 0x400) & 0x8
            texts.append(("*" if ticked else "") + buffer.value)
        return texts

    def colour_menu(row):
        window.click(COLOUR + row)
        check(within(5, lambda: windows(process.pid, "#32768")), "a colour opens a menu")
        texts = menu_texts()
        user32.SendMessageW(window.dialog, WM_CANCELMODE, 0, 0)
        check(within(5, lambda: not [w for w in windows(process.pid, "#32768") if user32.IsWindowVisible(w)]),
              "which closes")
        return texts

    check(colour_menu(0) == [("*" if name == "Blue" else "") + name for name in PRESETS] + ["", "Other colour\u2026"],
          "it offers the colours by name, with the one in use ticked, and any other")
    user32.PostMessageW(window.dialog, WM_COMMAND, PRESET + 0 * PRESET_SPAN + PRESETS.index("Purple"), 0)
    check(within(5, lambda: config_of(app)["Looks"]["Running"]["Colour"] == "8000FF"), "a colour of the list is stored")
    check("*Purple" in colour_menu(0), "and is the one ticked then")
    user32.PostMessageW(window.dialog, WM_COMMAND, PRESET + 3 * PRESET_SPAN + len(PRESETS), 0)
    user32.PostMessageW(window.dialog, WM_COMMAND, PRESET + 4 * PRESET_SPAN, 0)
    app.write("config.json", json.dumps({"Looks": {"Failed": {"Colour": "123456", "Style": "Solid"}}}))
    window.close()
    check(app.run("--quit") == 0 and process.wait(10) == 0, "--quit ends it for a colour of the user's own")
    process = app.start()
    started.append(process)
    window = Window(process)
    window.open()
    lights = Dialog(window, window.dialog)
    check(colour_menu(3)[-1] == "*Other colour\u2026" and not any(t.startswith("*") for t in colour_menu(3)[:-1]),
          "a colour that has no name is ticked as another")
    check(config_of(app)["Looks"]["Failed"]["Colour"] == "123456", "and numbers no colour has changed nothing")
    user32.PostMessageW(window.dialog, WM_COMMAND, PICK_COLOUR + 3, 0)
    picker = window.ask("Other colour opens the colour dialog")
    picker.close()
    check(picker.gone() and config_of(app)["Looks"]["Failed"]["Colour"] == "123456", "which changes nothing if closed")

    window.set_style(0, "Solid")
    window.set_style(3, "Solid")
    check(within(5, lambda: config_of(app)["Looks"]["Running"]["Style"] == "Solid"
                 and config_of(app)["Looks"]["Failed"]["Style"] == "Solid"), "Solid is stored again")
    check(within(2, lambda: not lights.shows(SWEEP_NOTE)), "and the note goes when nothing sweeps")
    window.turn_to(KEYS_PAGE)
    window.turn_to(LIGHTS_PAGE)
    check(not lights.shows(SWEEP_NOTE) and lights.shows(STYLE), "also after a turn to another page and back")
    window.close()
    app.send("SessionEnd")
    check(within(5, lambda: app.painted() is False), "the user's own lighting comes back")
    check(app.run("--quit") == 0 and process.wait(10) == 0, "--quit ends the copy that swept")


def main(exe, only=()):
    many = os.path.join(os.path.dirname(os.path.abspath(exe)), "Tapalight-many.exe")
    if not os.path.exists(many):
        fail("there is no %s: build.ps1 makes it" % many)
    # Each group by its name, with the program it runs. Each has a folder of its own and can be run alone.
    groups = (("first", run_tests, exe), ("codex", codex_tests, exe), ("window", window_tests, exe), ("power", power_tests, exe),
              ("keys", keys_tests, exe), ("picker", picker_tests, exe), ("review", review_tests, exe),
              ("dashboard", dashboard_tests, exe), ("multi", multi_tests, exe),
              ("pad", pad_tests, exe), ("dictation", dictation_tests, exe), ("real", real_key_tests, exe),
              ("plain", plain_key_tests, exe), ("upgrade", upgrade_tests, exe), ("upgrade3", upgrade_from_0_3_tests, exe),
              ("page", page_tests, exe), ("list", list_tests, exe), ("twenty", many_tests, many),
              ("theme", theme_tests, exe), ("twentydark", many_theme_tests, many), ("sweep", sweep_tests, exe))
    unknown = [name for name in only if name not in [group[0] for group in groups]]
    if unknown:
        fail("no group is called %s: there are %s" % (", ".join(unknown), ", ".join(group[0] for group in groups)))
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as free:
        free.bind(("127.0.0.1", PORT))  # fails if something has the port already
    with tempfile.TemporaryDirectory(prefix="tapalight-e2e-") as root:
        started = []
        try:
            for name, tests, program in groups:
                if only and name not in only:
                    continue
                print("--  " + name, flush=True)
                os.mkdir(os.path.join(root, name))
                try:
                    tests(App(program, os.path.join(root, name)), started)
                except (SystemExit, Exception) as error:
                    # Show the failing group and assertion on the PR, even without the full Windows log.
                    if os.environ.get("GITHUB_ACTIONS") == "true":
                        frame = error.__traceback__.tb_next or error.__traceback__
                        detail = str(error).replace("%", "%25").replace("\r", "%0D").replace("\n", "%0A")
                        print(f"::error file=tests/e2e.py,line={frame.tb_lineno},title=End-to-end test ({name})::{detail}",
                              flush=True)
                    raise
        finally:
            for process in started:  # only ones started here
                if process.poll() is None:
                    process.kill()
                    process.wait(10)
    print("e2e passed" if not only else "e2e passed for " + ", ".join(only) + " only")


def codex_tests(app, started):
    """Codex's requests for permission, where its settings leave them to the user and where they do not."""
    process = app.start()
    started.append(process)
    Window(process)  # once it is there the app listens
    hook = {"type": "command", "command": app.hook + " codex", "commandWindows": app.hook + " codex", "timeout": 5}
    with open(os.path.join(app.codex, "hooks.json"), "w", encoding="utf-8") as f:
        json.dump({"hooks": {event: [{"hooks": [hook]}] for event in (
            "SessionStart", "SessionEnd", "UserPromptSubmit", "PreToolUse", "PostToolUse", "PermissionRequest", "Stop",
            "SubagentStart", "SubagentStop", "Interrupt")}}, f)
    for reviewer, amber in (("user", True), ("auto_review", False)):
        with open(os.path.join(app.codex, "config.toml"), "w", encoding="utf-8") as f:
            f.write('approvals_reviewer = "%s"\n' % reviewer)
        app.send("UserPromptSubmit", "codex", turn_id="t1")
        check(within(10, lambda: app.painted() is True and app.wrote(RUNNING)), "Codex runs, reviewer: " + reviewer)
        app.send("PreToolUse", "codex", turn_id="t1", tool_name="Bash", tool_use_id="a")
        app.send("PermissionRequest", "codex", turn_id="t1", tool_name="Bash")
        check(within(3, lambda: app.wrote(ATTENTION)) == amber,
              "its request %s" % ("is shown as the user's" if amber else "is not shown as the user's"))
        app.send("Stop", "codex", turn_id="t1")
        check(within(5, lambda: app.wrote(DONE)), "and its turn ends")
        app.send("SessionEnd", "codex")
        check(within(5, lambda: app.painted() is False), "the user's own lighting comes back")
    check(app.run("--quit") == 0 and process.wait(10) == 0, "--quit ends the copy used for Codex")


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
    code = app.run("--quit")
    check(code == 2, "--quit exits 2 if the app does not end in 10 s (%s)" % code)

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
    if len(sys.argv) < 2:
        fail("usage: python -I e2e.py <Tapalight.exe> [group ...]")
    main(sys.argv[1], sys.argv[2:])
