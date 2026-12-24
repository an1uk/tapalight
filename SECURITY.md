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
- What Tapalight reads from outside itself (JSON settings files, what an AI tool hands the hook, the hook's messages,
  the keypad's replies) is fuzzed with ClusterFuzzLite under AddressSanitizer and UndefinedBehaviorSanitizer. One
  thing is not: Codex's `config.toml`, which Tapalight only reads, is read by two small readers of its own.

## What Tapalight does with your keyboard and keypad

Tapalight asks Windows for the keys F19 to F24 only, and sees no other typing. It installs no keyboard hook and
records nothing. It never saves anything to the keypad: the program has no command for that.

## Network use

Tapalight sends nothing off your PC. The hook program talks to the app over the PC's own loopback address.
