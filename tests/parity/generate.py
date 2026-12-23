"""The inputs of the parity check, from a fixed seed: python -I tests/parity/generate.py <folder>

events.txt      sequences of hook messages with times (S, E time hex, Q time, F app)
settings/*.json settings files as bytes; settings.txt says how each is connected
paths.txt       values of the variable that moves a settings folder
"""
import json
import random
import sys
from pathlib import Path

rng = random.Random(20261222)

SEQUENCES = 5000
SETTINGS = 200

CLAUDE = ["SessionStart", "SessionEnd", "UserPromptSubmit", "PreToolUse", "PostToolUse", "PostToolUseFailure",
          "PermissionRequest", "PermissionDenied", "Notification", "Elicitation", "ElicitationResult", "Stop",
          "StopFailure", "SubagentStart", "SubagentStop", "Interrupt"]
EVENTS = CLAUDE + ["PostToolBatch", "NoSuchEvent"]
WEIGHTS = {"UserPromptSubmit": 8, "PreToolUse": 9, "PostToolUse": 7, "PermissionRequest": 6, "Stop": 7,
           "SessionStart": 5, "SessionEnd": 3, "StopFailure": 3, "Interrupt": 3, "Notification": 3,
           "Elicitation": 2, "ElicitationResult": 2, "PostToolBatch": 2, "PostToolUseFailure": 2,
           "PermissionDenied": 2}
GAPS = [0, 0.25, 0.5, 1, 2, 5, 14.5, 15, 15.5, 16, 60, 119.5, 120, 120.5, 121, 600, 1799.5, 1800, 1800.5,
        7200, 28799.5, 28800, 28800.5]
GAP_WEIGHTS = [8, 10, 10, 10, 10, 6, 2, 2, 2, 2, 4, 1, 1, 1, 2, 2, 1, 1, 2, 1, 1, 1, 2]


def some(values, missing=0.25):
    return None if rng.random() < missing else rng.choice(values)


def datagram(app, session):
    """One hook message, mostly well formed. Never a repeated name, text after the object or half a pair."""
    name = rng.choices(EVENTS, [WEIGHTS.get(e, 1) for e in EVENTS])[0]
    message = {"app": app, "hook_event_name": name, "session_id": session}
    fields = {
        "turn_id": some(["t1", "t2", "t3"], 0.3),
        "tool_name": some(["Bash", "Edit", "Agent"], 0.2),
        "tool_use_id": some(["c1", "c2", "c3"], 0.2),
        "agent_id": some(["a1", "a2"], 0.75),
    }
    if rng.random() < 0.1:
        fields["prompt_id"] = rng.choice(["t1", "t2"])
    if name == "SessionStart":
        fields["source"] = some(["startup", "resume", "fork", "fork", "compact", "clear"], 0.15)
    if name == "Notification":
        fields["notification_type"] = some(["permission_prompt", "elicitation_dialog", "idle_prompt"], 0.15)
    if name == "Stop" and rng.random() < 0.35:
        fields["background_tasks"] = rng.choice(
            [[], ["shell"], ["monitor", "shell"], ["subagent"], ["shell", "local_agent"], ["unknown"]])
    message.update({k: v for k, v in fields.items() if v is not None})

    odd = rng.random()
    if odd < 0.02:  # wrong types read as absent
        key = rng.choice(["turn_id", "tool_name", "tool_use_id", "agent_id", "source", "notification_type",
                          "background_tasks", "session_id", "app", "hook_event_name", "prompt_id"])
        message[key] = rng.choice([None, 5, True, {"a": 1}, [1, "shell", None], "", "x"])
    elif odd < 0.03:
        key = rng.choice(["app", "hook_event_name", "session_id"])
        del message[key]
    elif odd < 0.04:
        message[rng.choice(["extra", "cwd"])] = rng.choice(
            ["é 漢 😀 \u00a0\u2028", -0.0, 1.5e300, [[[{}]]], "a\nb\t\"\\"])

    text = json.dumps(message, ensure_ascii=rng.random() < 0.5,
                      separators=rng.choice([(",", ":"), (", ", ": ")]))
    broken = rng.random()
    if broken < 0.004:
        text = text[: rng.randrange(len(text))]
    elif broken < 0.006:
        text = rng.choice(["", "[]", "5", '"x"', "null", "{", "{}", "nonsense", "\ufeff" + text,
                           "// c\n" + text, text[:-1] + ",}", " \r\n" + text + " \n"])
    elif broken < 0.008:  # nested as far as both readers go, and one further
        depth = rng.choice([62, 63, 64, 65])
        text = text[:-1] + ',"deep":' + "[" * depth + "]" * depth + "}"
    return text.encode("utf-8")


def events():
    lines = []
    for _ in range(SEQUENCES):
        lines.append("S")
        keys = [(app, session) for app in ["claude", "codex"] for session in ["s1", "s2"]]
        keys += [("claude", "s3"), ("codex", "s3"), ("other", "s1")]
        keys = rng.sample(keys, rng.choice([1, 1, 2, 2, 3, 4]))
        now = float(rng.choice([0, 1000, 5000]))
        for _ in range(rng.randint(3, 40)):
            now += rng.choices(GAPS, GAP_WEIGHTS)[0]
            if rng.random() < 0.06:
                lines.append(f"Q {now}")
            elif rng.random() < 0.01:
                lines.append(f"F {rng.choice(['claude', 'codex'])}")
            else:
                lines.append(f"E {now} {datagram(*rng.choice(keys)).hex() or '-'}")
    return lines


# Settings files are written as text, so that numbers, escapes and layout are exactly what is wanted.
class Raw(str):
    """Goes into the file as it is."""


def quote(text):
    ensure = rng.random() < 0.2
    out = json.dumps(text, ensure_ascii=ensure)
    if not ensure and rng.random() < 0.1:
        out = out.replace("/", "\\/")
    return out


def render(value, newline, indent, level=0):
    if isinstance(value, Raw):
        return str(value)
    if isinstance(value, str):
        return quote(value)
    if value is None or isinstance(value, bool):
        return json.dumps(value)
    if isinstance(value, (int, float)):
        return repr(value)
    if isinstance(value, dict):
        opening, closing = "{", "}"
        items = [quote(k) + (":" if indent is None else ": ") + render(v, newline, indent, level + 1)
                 for k, v in value.items()]
    else:
        opening, closing = "[", "]"
        items = [render(v, newline, indent, level + 1) for v in value]
    if not items or indent is None:
        return opening + ",".join(items) + closing
    pad = newline + indent * (level + 1)
    return opening + pad + ("," + pad).join(items) + newline + indent * level + closing


NUMBERS = ["0", "-0", "-0.0", "1.0", "0.10", "1e400", "-1E-400", "1E+2", "123456789012345678901234567890",
           "3.14159265358979323846264338327950288", "2e05", "42"]
# What a person may have typed. The second list is what 0.1.0 wrote back as \u escapes.
PLAIN_STRINGS = ["", "node format.js", "a \"quoted\" word", "C:\\Users\\a b\\x.cmd", "<tag> & 'more'", "+`=",
                 "é ñ ü", "漢字かな", "😀 𝄞", "line\nbreak\ttab\r\b\f", "\u0001\u001f", "a/b", "\\u00e9 literally",
                 "\\uD83D\\uDE00 literally", "\\\\u0041"]
ESCAPED_BY_010 = ["\u00a0", "\u007f", "\u2028\u2029", "\ue000", "\u3000", "\ufeff", "\u200b", "\ufffd",
                  "\uffff", "\U0010fffd", "\u0085", "\u0378", "\u1680 x \u205f"]


def user_string(rich):
    if rich and rng.random() < 0.25:
        return "u" + rng.choice(ESCAPED_BY_010)
    return rng.choice(PLAIN_STRINGS)


def user_value(rich, depth=0):
    kind = rng.randrange(8 if depth < 3 else 5)
    if kind == 0:
        return Raw(rng.choice(NUMBERS))
    if kind == 1:
        return rng.choice([True, False, None])
    if kind in (2, 3, 4):
        return user_string(rich)
    if kind == 5:
        return [user_value(rich, depth + 1) for _ in range(rng.randrange(3))]
    return {rng.choice(["a", "b", "model", "env", "é", "漢", "with space", "hooks", "command"]) + str(i):
            user_value(rich, depth + 1) for i in range(rng.randrange(4))}


OLD_COMMANDS = [
    r"C:\Program Files\Tapalight\tapalight-hook.exe",
    r"C:\Users\x\AppData\Local\Programs\Tapalight\tapalight-hook.exe codex",
    r"C:\Old\Tapalight-Hook.EXE codex",
    '"C:\\Program Files\\Tapalight\\tapalight-hook.exe" codex',
    'cmd /d /c "C:\\Program Files\\Tapalight\\tapalight-hook.exe" codex',
    "cmd /d /c C:\\T\\tapalight-hook.exe codex",
    "  C:/T/tapalight-hook.exe  ",
    "\u00a0C:\\T\\tapalight-hook.exe\u2003",
    "tapalight-hook.exe", "C:tapalight-hook.exe", "tapalight-hook.exe codex",
    '"C:\\é 漢\\tapalight-hook.exe"',
]
NOT_OURS = [
    "my-tapalight-hook.exe", r"C:\T\tapalight-hook.exe.bak", r"C:\T\tapalight-hook.exe claude",
    '"C:\\T\\tapalight-hook.exe', r"C:\tapalight-hook.exe\other.exe", "tapalight-hook",
    'powershell -c "C:\\T\\tapalight-hook.exe"', "CMD /D /C \"C:\\T\\tapalight-hook.exe\" codex",
    "node notify.js", "echo done", "", "codex",
]


def our_hook():
    command = rng.choice(OLD_COMMANDS)
    hook = {"type": "command", "command": command}
    if rng.random() < 0.5:
        hook["args"] = ["claude"]
    if rng.random() < 0.3:
        hook["commandWindows"] = command
    hook["timeout"] = Raw("5")
    return hook


def their_hook(rich):
    hook = {"type": "command", "command": rng.choice(NOT_OURS) if rng.random() < 0.6 else user_string(rich)}
    if rng.random() < 0.2:
        hook = {"type": "prompt", "prompt": user_string(rich)}
    if rng.random() < 0.1:
        hook["command"] = rng.choice([Raw("5"), None, ["tapalight-hook.exe"]])
    if rng.random() < 0.3:
        hook["extra"] = user_value(rich, 1)
    return hook


def group(rich, old):
    hooks = []
    for _ in range(rng.choice([0, 1, 1, 1, 2, 3])):
        hooks.append(our_hook() if old and rng.random() < 0.5 else their_hook(rich))
    result = {}
    if rng.random() < 0.3:
        result["matcher"] = rng.choice(["Bash", "Edit|Write", "*", ""])
    result["hooks"] = hooks
    if rng.random() < 0.15:
        result[rng.choice(["note", "é"])] = user_value(rich, 1)
    return result


def document(rich, old):
    root = {}
    for i in range(rng.randrange(4)):
        root[rng.choice(["model", "env", "permissions", "theme", "é", "statusLine"]) + (str(i) if i else "")] = \
            user_value(rich)
    if old or rng.random() < 0.7:
        events = {}
        names = rng.sample(CLAUDE + ["PreCompact", "Custom Event", "é"], rng.choice([0, 1, 2, 3, 6]))
        if old and not names:
            names = ["Stop"]
        for name in names:
            events[name] = [group(rich, old) for _ in range(rng.choice([0, 1, 1, 2, 3]))]
        if old:  # at least one entry of ours
            events[names[0]].append({"hooks": [our_hook()]})
        items = list(root.items())
        items.insert(rng.randrange(len(items) + 1), ("hooks", events))
        root = dict(items)
    return root


def nested(depth):
    """An object whose innermost array is `depth` containers down, counting the object."""
    return '{"deep":' + "[" * (depth - 1) + "]" * (depth - 1) + ',"note":"tapalight-hook"}'


BROKEN = [
    "[]", '"tapalight-hook"', "null", "", "   ", "{", '{"a":1,}', '{"a":1} x', '{"a":1}{}', '{/*c*/"a":1}',
    '{"a":01}', '{"a":+1}', '{"a":1.}', '{"a":.5}', '{"a":NaN}', "{'a':1}", '{"a":"\t"}', '{"a":"\\x"}',
    '{"a":1,"a":2}', '{"hooks":{},"hooks":{}}', '{"x":{"b":1,"b":2}}', '{"hooks":null}', '{"hooks":[]}',
    '{"hooks":{"Stop":{}}}', '{"hooks":{"Stop":[1]}}', '{"hooks":{"Stop":[{}]}}', '{"hooks":{"Stop":null}}',
    '{"hooks":{"Stop":[{"hooks":{}}]}}', '{"hooks":{"Stop":[{"hooks":["tapalight-hook.exe"]}]}}',
    '{"a":"\\ud800"}', '{"a":"\\udc00 tapalight-hook"}', '{"\\ud800":1}',
    '{"hooks":{"Stop":[{"hooks":[{"command":"\\ud800"}]}]}}',
    '{"hooks":{"Stop":[{"hooks":[{"command":"C:\\\\\\ud800\\\\tapalight-hook.exe"}]}]}}',
    nested(64), nested(65),
]

HOOKS = [
    r"C:\Program Files\Tapalight\tapalight-hook.exe",
    r"C:\Users\x\AppData\Local\Programs\Tapalight\tapalight-hook.exe",
    r"C:\T\tapalight-hook.exe",
    r"C:\Users\José Müller\漢\tapalight-hook.exe",
    r"C:\Users\a+b,c\tapalight-hook.exe",
    r"C:\Users\R&D\tapalight-hook.exe",
    r"C:\100%\tapalight-hook.exe",
    "C:\\a\u00a0b\\tapalight-hook.exe",
    "C:\\\ue000 \u2028\\tapalight-hook.exe",
    "C:\\😀\\tapalight-hook.exe",
]
HOOK_WEIGHTS = [6, 5, 5, 3, 2, 1, 1, 1, 1, 1]


def settings(folder):
    out = folder / "settings"
    out.mkdir(parents=True)
    manifest = []
    broken = list(BROKEN)
    for number in range(SETTINGS):
        data = None  # no file at all
        kind = number % 20
        if number < 2:
            pass
        elif number % 4 == 3 and broken:
            data = broken.pop(0).encode("utf-8")
            if rng.random() < 0.2:
                data = b"\xef\xbb\xbf" + data
        else:
            old = number % 3 != 0
            text_newline = rng.choice(["\r\n", "\n"])
            indent = rng.choice(["  ", "  ", "    ", "\t", "", None])
            text = render(document(number % 4 == 1, old), text_newline, indent)
            if rng.random() < 0.6:
                text += text_newline
            data = text.encode("utf-8")
            if rng.random() < 0.15:
                data = b"\xef\xbb\xbf" + data
            if kind == 6:
                data = rng.choice([text.encode("utf-16"), data + b"\x00", data.replace(b'"', b'"\xff', 1),
                                   b"\xef\xbb\xbf\xef\xbb\xbf{}"])
        name = f"{number:03d}"
        if data is not None:
            (out / f"{name}.json").write_bytes(data)
        manifest.append(f"{name}\t{rng.choices(HOOKS, HOOK_WEIGHTS)[0]}")
    assert not broken, "not every broken file was used"
    return manifest


PATHS = [None, "", " ", "\t ", "\u00a0\u3000", r"C:\cfg", "C:\\cfg\\", "C:/cfg", "C:", "cfg", r"..\cfg",
         r"\cfg", "\\\\server\\share", r"D:\é 漢\😀", " C:\\lead", "\u200b"]


def main():
    folder = Path(sys.argv[1])
    folder.mkdir(parents=True, exist_ok=True)
    (folder / "events.txt").write_text("\n".join(events()) + "\n", "ascii", newline="\n")
    (folder / "settings.txt").write_bytes(("\n".join(settings(folder)) + "\n").encode("utf-8"))
    (folder / "paths.txt").write_bytes("".join(
        ("unset" if p is None else "=" + p) + "\n" for p in PATHS).encode("utf-8"))


main()
