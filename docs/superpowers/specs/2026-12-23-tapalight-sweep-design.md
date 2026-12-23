# Tapalight 0.5.0: sweeping lights and a tab for the AI tools

## Why

The user asked for two things on 2026-12-23:

- "I think AI tools needs its own tab."
- "A sweeping lights option would be nice. Like the nightrider car lights so the lights would appear to sweep left
  to right and back, while also slightly pulsing as each light shows up."

Asked which sweep to build, they chose both, with one way as the default.

## What was learnt on the keypad (2026-12-23, unsaved writes, with the user watching)

- The keypad's own wave effect does not move in one colour.
- In a light record's first slot, byte `0x12` is how long a pulse stays bright and byte `0x13` how long it stays
  dark, in units of 8 ms. The fade itself takes about a second at the fastest speed and cannot be shortened.
- A pulse starts when its record is written. Pulses written a moment apart stay that far apart with no more writes.
- One way, bright 5, dark 100, 0.44 s between lights: "better, stayed in step".
- There and back with the pulse alone, at 0.4 s or 0.7 s a step: lights flash out of turn.
- There and back at 0.7 s a step, each light switched off two steps after its pulse: "no lights appeared out of
  turn, much better". 47 writes in 20 s, about 8,500 an hour.
- Crisp there and back (steady on, then off, 0.25 s a step) also reads well, at 29,000 to 38,000 writes an hour.

## Approaches

1. **The keypad's wave effect.** Ruled out: it does not move in one colour.
2. **Pulses started in turn (chosen for one way).** Four writes, then the keypad runs it alone. No there and back.
3. **Pulse, then switched off (chosen for there and back).** About 2.4 writes a second while it shows. Keeps the
   fade the user asked for, at a quarter of the writes of the crisp kind.
4. **Crisp, with or without a dim trail.** Not built now: four times the writes, and no fade. It can be added as
   another style later.

## Goals

- Each status has a style: Solid, Pulse, Sweep, or Sweep there and back. Running, done, failed and "needs you" keep
  their present defaults. Sweep is offered first of the two sweeps, and is what the README recommends.
- The settings window has three tabs: Status lights, Keys and dial, AI tools.
- A config file of 0.4 reads as before (`"Pulse": true` is Pulse). 0.5 writes `"Style"`, and still writes `"Pulse"`
  so that 0.4 reads a sweep as a pulse.

## Not goals, and what must not happen

- No save command, ever. No write to any slot but the first. No write to a key because of a sweep.
- A light that someone else has changed is never overwritten, mid-sweep included.
- The engine never sleeps to time a sweep: the steps are driven by its clock, so keys stay as quick as now.
- No sweep while paused, asleep, suspended or quiet. Quitting, sleeping and unplugging restore as now.
- Nothing is animated from the PC for Solid, Pulse or one-way Sweep.

## Design

**Lights, left to right:** records 2, 1, 0, 3 (left key, middle key, right key, dial).

**Sweep.** Each light gets mode `0x02`, bright 5, dark 100, the colour. They are written 0.44 s apart. A light keeps
what it showed before until its turn. After the fourth write nothing more is sent. If the keypad is replugged, or a
record is found changed back at the 10 s recheck, the sweep starts again from the left.

**Sweep there and back.** The path is left, middle, right, dial, right, middle, and round again, one step every
0.7 s. At each step the next light gets mode `0x02`, bright 5, dark 255, the colour, and the light of two steps
ago gets steady black. Every write is preceded by a read of that light: unless it holds something Tapalight wrote
in this painted state, it is left alone. Every record this can write is on disk before the first write, as now, and
the file is not touched again while the sweep runs.

**The allow list** (`writable` in `packets.cpp`) also lets through mode `0x02` with timing 5/100 or 5/255. For every
other look the timing bytes must be the original's, as now.

**Recognising our own.** A sweeping light, without its timing, is a pulse of that colour, so `looks.json` needs no
new format. Steady black is remembered as a look.

**Try.** The Try button shows a sweep for 8 seconds, not 3.

**Window.** The tick box "pulse" becomes a drop-down list with the four styles. Under the rows of the page, while
any status is set to there and back: "There and back sends the keypad a command about twice a second while it
shows. Nothing is saved to the keypad." The list of AI tools, with its Connect buttons and notes, moves to the third
tab, which gives it the height of the page. The line about the keypad, the status, the problem box, Start with
Windows, About and Close stay on every tab.

## Tests

- Unit: paint, shows and the allow list for the new records; config read, write and a 0.4 file; the order and times
  of a sweep with a pretend clock; start again after a replug; there and back for two rounds; a light changed by
  someone else is left alone; nothing is written while paused or suspended; restore from the middle of a sweep.
- The fuzz target keeps holding: only the listed records can be built.
- End to end, pretend keypad: the three tabs, the tool list on its own tab, the drop-down in light and dark, a
  sweep's writes in order, Try.

## Left to try with the user

The built app's sweeps on the real keypad; a sweep across sleep and replug. Whether unsaved writes wear the
keypad at all is still not proven; the README says so beside the there-and-back style.

## Added while building (asked for by the owner)

- **Colours by name.** A colour opens a menu of nine named colours (red, orange, yellow, green, cyan, blue, purple,
  pink, white), the one in use ticked, with "Other colour…" for the colour dialog there was before.
- **The AI tools page says what it does not do.** The list of tools is the same on every PC; Tapalight does not look
  for what is installed, and reads only each tool's settings file to see whether it is connected. The page and the
  readme say so. Tools are therefore not greyed out when absent: that would need the looking the note rules out.
