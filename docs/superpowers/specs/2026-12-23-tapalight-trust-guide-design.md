# A tool that has to accept the hooks: saying so, and saying when it has

2026-12-23. For 0.7.0.

## Why

Codex runs a hook only after its user has reviewed and trusted it. Tapalight wrote its hooks into Codex's
`hooks.json`, showed "Connected", and heard nothing: the one message that said why was shown once, after
Connect, and then gone. The user asked whether accepting the hooks could be automated, or the user guided
through it.

## What it does

- A connected tool that has not accepted the hooks yet is shown as **"Waiting for you to trust it in
  Codex"**, not as "Connected". The line under it says what to do: "In Codex, review and trust the new hooks."
- When the tool has accepted them the row says "Connected, nothing heard yet", as before, with no click.
- An event heard from the tool counts for more than what its files seem to say: a tool that is heard from
  is never shown as waiting.
- The message after Connect names the steps, and has a second button, **Open Codex**, beside OK.
- Codex's two events that it allows 3 seconds for (`SessionEnd`, `Interrupt`) are written with 3, not 5, so
  that Codex stops saying it has cut them down.

## What it does not do

- **It never accepts the hooks itself.** Tapalight could write the approval into Codex's `config.toml`. That
  check exists so that no program installs hooks unseen, so Tapalight only reads it.
- It does not look for what is installed. It reads one more file of a tool it is connected to, and the note
  on the page says "settings files".

## Approaches

1. **Write the approval for the user.** Rejected, as above; it would also lean on a hash Codex computes from
   its own normalised form of a hook, which is not documented and may change.
2. **Only a better message after Connect.** Cheap, but the state lasts and the message does not: a user who
   closes it has "Connected" and silence again.
3. **Read the tool's record of what it trusts, and show it** (chosen). The state is on the page for as long
   as it lasts, and ends by itself.

## How Codex records it (read from its source, and seen in a real `config.toml` on 2026-12-23)

`config.toml`, beside `hooks.json`, has a table for each hook it has been asked about:

```toml
[hooks.state.'C:\Users\someone\.codex\hooks.json:session_start:0:0']
trusted_hash = "sha256:…"
```

The key is the path of the hooks file, the event in snake case, the number of the group in that event's
list and the number of the hook in the group. `enabled = false` in the table turns the hook off. No table,
or a hash that is not that of the hook as it now stands, means it is not run.

Tapalight counts a tool as having accepted when every event it wrote has such a table with a
`trusted_hash` and without `enabled = false`.

## Known limits

- Tapalight cannot compute the hash, so a hook that changed after it was trusted looks trusted. This
  happens to those who reconnect Codex with 0.7.0 after trusting 0.6.0's hooks: the two with the new time
  limit are asked about again by Codex, and the page says "Connected" meanwhile.
- Only tables written as above are read (the form Codex writes). If Codex wrote them otherwise the row
  would say "Waiting" until the first event was heard.
- Where Codex's desktop app shows the review has not been seen; the terminal says "Hooks need review" at
  its start, and `/hooks` opens the list. The words in the app name both.

## For the builder

- `Tool` gets `accepted` (a function, nullptr for a tool that asks nobody) and `acceptNote`; `entry` is told
  the event. Each stays in the tool's own file.
- `settings.h` gets `ourHooks(file)`: where our entries stand, for the keys.
- `Connections::waiting(tool)`; `tool_row_text` and the list's note line take it.
- `showMessage` takes the words of a second button and says whether it was chosen.
