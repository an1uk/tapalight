# Tapalight

Lights up a **FiiO KB1** keypad to show what your AI coding tools are doing, so you know when **Claude Code** or
**Codex** needs you without watching the screen. Its three keys and dial can then accept, dictate, stop, scroll and
take you to the session that is waiting.

[![Support me on Ko-fi](https://ko-fi.com/img/githubbutton_sm.svg)](https://ko-fi.com/an1uk)

| Keypad | Meaning |
|---|---|
| Your own lighting | Idle |
| Blue | Working |
| Pulsing amber | Waiting for your approval or answer |
| Green | Finished |
| Red | The turn failed |

This is early software (0.8), and its keys have been tried only briefly on one real keypad.
[docs/details.md](docs/details.md) has what has and has not been tried, the known limits and everything else that
used to be on this page.

## How to use it

You need Windows 10 (1809) or later, 64-bit, and a FiiO KB1 on firmware `0903`.

1. **Install.** Download `TapalightSetup.exe` from [Releases](https://github.com/an1uk/tapalight/releases) and run
   it. It is not code-signed, so Windows SmartScreen warns you: choose *More info*, then *Run anyway*. It needs no
   administrator rights.
2. **Connect.** Double-click the Tapalight dot by the clock. On **AI tools**, press **Connect** beside Claude Code
   or Codex. Restart any open Claude sessions. Codex runs the hooks only once you have trusted them there, under
   **Settings > Hooks**, or by typing `/hooks` in Codex in a terminal; the row says "Waiting" until you have. The lights now work.
3. **Set the keys.** On **Keys and dial**, press **Use this layout**:

   | Control | What it does |
   |---|---|
   | Left key | Accept or send: presses Enter, only while an AI app, a terminal, VS Code or Cursor is in front |
   | Middle key | Dictate: hold it, speak, let go |
   | Right key | Stop or reject: presses Esc, in the same places only |
   | Dial, turned | Scroll |
   | Dial, pressed | Go to the session that needs you |

   To change one, click it in the picture of the keypad, or press it on the keypad, and choose what it does. With
   several chats at once, try **Choose an AI session**: the key opens a list, the dial moves in it.

The colours and styles of the lights are on **Status lights**. Everything applies at once.

Worth knowing:

- **Accept presses Enter for you.** Read what it approves. In VS Code and Cursor it goes to whatever has the focus,
  so while you are in a file it starts a new line.
- **A key that can do nothing usually says why**, in a short Windows message.
- **Nothing is saved to the keypad.** Your own keys and lighting come back when you quit Tapalight.
- **Quit Tapalight before using a keypad configurator.** Saving there while it runs could make its temporary keys
  permanent.
- **Dictation is the AI tool's own.** In Claude, turn on **Settings > Desktop app > Quick write > Dictate
  anywhere**; in Claude Code, `/voice`. Tapalight never presses Enter after dictating.

## Privacy

- Tapalight sends nothing off your PC, and logs neither events nor what your keys do.
- It sees no typing. From Windows it takes the keys F19 to F24, which hardly any keyboard has, and no others. It
  also asks Windows which program is in front, whether Ctrl, Shift, Alt or the Windows key is held, whether a key
  it lent to the keypad is down, and which keyboard layouts there are.
- From an AI tool it is told event names, tool names, IDs and the name of the folder a chat works in, without the
  rest of the path. That name is kept in memory only. Never prompts, commands, file paths or replies.
- It does not look for which programs are installed. Of each AI tool it reads only the settings file its hooks go
  in, to see whether it is connected, and for Codex also `config.toml` beside it, to see whether you or Codex's own
  reviewer answers its requests and whether you have trusted the hooks. To bring an AI app or a terminal to the front it looks through the open
  windows for one, by the program's name, and before it opens a link it asks Windows whether any app opens such
  links.
- Outside its own folder, `%LOCALAPPDATA%\Tapalight`, it changes only the hook entries in Claude's `settings.json`
  and Codex's `hooks.json`, and Windows' start-up entry if you tick **Start with Windows**. A backup of a settings
  file is made before each change, and **Disconnect** or uninstalling removes the entries.
- The source is here, under the MIT licence. Every change is built, tested and scanned on GitHub
  ([SECURITY.md](SECURITY.md)).

## How to build it

You need Windows, `g++` and `windres` from [LLVM-MinGW](https://github.com/mstorsjo/llvm-mingw) on the `PATH`, and
[Inno Setup 6](https://jrsoftware.org/isinfo.php) for the installer.

```powershell
.\build.ps1              # tests, programs and dist\TapalightSetup.exe
.\build.ps1 -TestsOnly   # tests and programs into build\; Inno Setup not needed
python -I tests/e2e.py build\Tapalight.exe   # the real app with a pretend keypad (needs Python)
```

Try it without a keypad: `build\Tapalight.exe --simulate`.

How the KB1 describes its keys was learnt from
[fiio-kb1k-config](https://github.com/paulboony/fiio-kb1k-config) (MIT) by paulboony.

Not affiliated with FiiO, Anthropic or OpenAI. MIT licence.
