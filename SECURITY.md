# Security policy

## Reporting a vulnerability

Please report security problems **privately** through GitHub:
[Report a vulnerability](https://github.com/an1uk/tapalight/security/advisories/new).
Please don't open a public issue for them.

## Supported versions

Only the latest release is supported.

## How Tapalight is checked and built

- Every change is built by GitHub Actions ([build workflow](.github/workflows/build.yml)) with warnings as
  errors, and has to pass the unit tests and a run of the real app against a pretend keypad.
- From the first release after 0.4.0, the installer is built there from the tagged source, never on a
  developer's PC, and carries a SHA-256 checksum and signed build provenance:

  ```
  gh attestation verify TapalightSetup.exe -R an1uk/tapalight
  ```

  Releases up to 0.4.0 were built on the developer's PC and list a checksum only.
- All GitHub Actions are pinned to exact commits, the compiler download is pinned by checksum, and the fuzzing
  image is pinned by digest.
- The code is scanned by CodeQL, and supply-chain practices are checked by OpenSSF Scorecard.
- These readers of what comes from outside Tapalight are fuzzed with ClusterFuzzLite under AddressSanitizer and
  UndefinedBehaviorSanitizer: the JSON reader that reads every JSON settings file before anything in it is used or
  changed, the hook's reader of what an AI tool hands it, the app's reader of the hook's messages, the reader of
  the keypad's replies, and the two readers of Codex's `config.toml`. The making of the packet that writes a key is
  fuzzed with them. Nothing else is: not the search of a tool's settings file for the hook's name before the tool
  is disconnected, not what Tapalight makes of a settings file once it has been read as JSON, of a shortcut you
  typed or of the events over time, nor what it takes from Windows and from its own pipe.

## What Tapalight does with your keyboard and keypad

Tapalight registers only F19 to F24 as hotkeys. It also checks whether a modifier or a shortcut lent to
the keypad is held. The dictation light can respond to the same shortcut held on another keyboard.
Tapalight installs no keyboard hook, records no keystrokes and never accesses the microphone.
It never saves anything to the keypad.

## Network use

Tapalight sends nothing off your PC. The hook program talks to the app over the PC's own loopback address.
