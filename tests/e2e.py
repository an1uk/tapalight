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


def main(exe):
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as free:
        free.bind(("127.0.0.1", PORT))  # fails if something has the port already
    with tempfile.TemporaryDirectory(prefix="tapalight-e2e-") as root:
        app = App(exe, root)
        started = []
        try:
            run_tests(app, started)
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
