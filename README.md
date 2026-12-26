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

   To change one, click it in the picture of the keypad, or press it on the keypad, and choose what it does.

   For several chats, try **Keys and dial → Layout → Review chats**. A steady dial opens a single chat
   directly when it has its own link. A pulsing dial opens a list. Turn to highlight a chat and press to
   choose. Letters distinguish chats in the same folder. The list counts questions and permission requests
   separately. An approved command may still count until it finishes.

   To focus on requests, select **Dial press → Something else → AI: Review waiting chats**. One waiting
   chat with a direct link opens immediately, even while other chats work. Several waits give you a
   filtered list. When nobody is waiting, pressing the dial lists all sessions.

   With **Layout → Multi-agent**, the left and middle keys each light up for one chat. Press either key
   to visit its chat. The right key is **Stop** and lights up red. The dial shows the most urgent status
   among the remaining chats. Press it to choose from all sessions. This layout replaces the dedicated
   Accept and Dictate keys.

   **Hold the dial with the chat list open** to see actions for the highlighted chat. Release, turn to
   choose and press to confirm. You can pin a chat to a chat key, snooze a request or clear a finished
   result. **Stop** still acts immediately.

   **Save as…** on **Keys and dial** names your current layout. Use **Switch layout** in the tray menu
   or assign **Something else → Keypad: Switch layout** to a key. Turn the dial to choose and press to
   switch. [Saved layouts](docs/details.md#saved-layouts) share your dictation settings.

Right-click the **Tapalight dot by the clock** to see how many chats need you, open a waiting or working chat,
clear an individual result, or pause lights and alerts for 15 minutes. The keys keep working while paused.
Under **Request reminders**, choose a question or permission request to mark it seen or snooze it for
5 or 15 minutes. The request stays open in the AI tool. A new request can light up the same key immediately.
Use **Chat nicknames** to give a chat a temporary name like *Login fix*. When a tool reports the
operation, the [tray menu](docs/details.md#tray-menu) shows it alongside the age of the request.

The colours and styles of the lights are on **Status lights**. Everything applies at once.

Worth knowing:

- **Accept presses Enter for you.** Read what it approves. In VS Code and Cursor it goes to whatever has the focus,
  so while you are in a file it starts a new line. Tapalight blocks Accept while you choose a chat and for one
  second after asking Windows to open it. Always check which chat came forward.
- **A key that can do nothing usually says why**, in a short Windows message.
- **Nothing is saved to the keypad.** Your own keys and lighting come back when you quit Tapalight.
- **Quit Tapalight before using a keypad configurator.** Saving there while it runs could make its temporary keys
  permanent.
- **Dictation is the AI tool's own.** In Claude, turn on **Settings > Desktop app > Quick write > Dictate
  anywhere**. In Claude Code, turn on `/voice`. Steady cyan helps you prepare to dictate, pulsing cyan means
  the shortcut is active, and steady amber asks you to return to the app to finish. Tapalight cannot tell
  whether the microphone is live. It never presses Enter after dictating.

## Privacy

- Tapalight sends nothing off your PC, and logs neither events nor what your keys do.
- It registers only F19 to F24 as hotkeys. It also asks Windows which program is in front, which keyboard layouts
  there are and whether a modifier or a key lent to the keypad is held. Holding the same dictation shortcut on
  another keyboard can light the dictation key too. Tapalight never reads typed text or records audio.
- From an AI tool it is told event names, tool names, IDs and the name of the folder a chat works in, without the
  rest of the path. Folder names and chat nicknames stay in memory. The hook omits prompts, commands,
  file paths and replies.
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
