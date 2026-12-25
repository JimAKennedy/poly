---
class: gated
---

# Poly Cubase Transport Driver

`play_scenario.py` drives Cubase's transport headlessly for the Cubase-in-the-loop
nightly. It opens the `poly-test` loopMIDI virtual port, waits for the MIDI
Remote script's ready ping, plays a fixed number of bars, and stops.

`remote.py` (M004) drives the rest of the MIDI Remote surface: `editor
open|close` (S04), `save` (S01), `export` (opens Export Audio Mixdown, S06) and
`automate` (S07: a baseline pass, a pass that writes a lane-0 "Active"
automation lane with Poly's W switch on, and a pass that reads it back). It
reuses this driver's ready handshake and constants; the CC map is in
`tests/cubase/midi-remote/README.md`.

## What it does

1. Opens the `poly-test` input and output ports (substring match on the port
   name, so loopMIDI's `-1`/`-2` suffixes are tolerated).
2. Waits (bounded, fails loud) for the ready ping —
   `CC 119 value 127` — that `JkDigital_PolyTest.js` emits on activation.
3. Sends **locate-to-zero** then **transport START** (CC 22, then CC 20).
4. Sleeps for the scenario duration (`bars × beats/bar × 60/tempo`, plus a small
   tail so the last beat's notes are captured).
5. Sends **transport STOP** (CC 21) and exits.

The driver controls transport only. Poly's MIDI output is captured downstream by
`poly_midi_probe`, which writes JSONL to `POLY_PROBE_OUTPUT` from within
`process()` during playback (so the file is on disk before the runner's
hard-kill quit). The probe-vs-golden comparison is a separate step
(`tests/cubase/compare_probe_golden.py`).

## Protocol

Shared with `tests/cubase/midi-remote/JkDigital_PolyTest.js` — change both together.

| Direction | MIDI | Meaning |
|---|---|---|
| driver → Cubase | CC 20, value 127, ch 1 | transport START |
| driver → Cubase | CC 21, value 127, ch 1 | transport STOP |
| driver → Cubase | CC 22, value 127, ch 1 | LOCATE to zero |
| driver → Cubase | CC 29, value 127, ch 1 | to the right locator (`--then-from-right`) |
| Cubase → driver | CC 119, value 127, ch 1 | ready ping |

## Usage

```
pip install -r requirements.txt
python play_scenario.py --bars 4 --tempo 120 --beats-per-bar 4
```

`--bars`, `--tempo`, and `--beats-per-bar` are parameterized so S09 and future
scenarios reuse the driver. Defaults are 4 bars at 120 BPM in 4/4, matching the
committed golden `tests/golden/processor_default_4bars.txt`.

`--then-from-right BARS` jumps to the right locator once the passage has played, with the
transport still rolling, and plays that many bars more. `--replay-pass` does the same from the
left locator. Give one or the other.

### Exit codes

| Code | Meaning |
|---|---|
| 0 | scenario played and stopped cleanly |
| 1 | runtime failure (mido missing, unexpected error — see logged phase) |
| 2 | timed out waiting for the ready ping |
| 3 | `poly-test` port not found |

## Phase logging

Each phase logs a structured stdout line for diagnosis from the captured job
log: `start`, `port-open`, `ready-received`, `scenario-start`, `scenario-end`,
`teardown`, `done`, or `error`.

After `scenario-end`, the driver drains the output port (so the final CC_STOP
reaches the loopback) and then **force-exits with `os._exit(0)`** rather than
letting the `with` block close the mido ports. Closing a python-rtmidi input
port on Windows joins its callback thread, and that join hangs indefinitely when
CC traffic is still arriving on the loopback — the scenario completes but the
process never exits, pinning the runner until the job timeout. Nothing after the
stop needs the ports (the probe flushes `probe.jsonl` from within `process()`
during playback — on disk well before the stop — and the OS reclaims the ports
on exit), so the `teardown` line is the last thing printed on a healthy run and
`done` is unreachable on the scenario path.

## Verification

- **Dev machine:** `python -m py_compile play_scenario.py` and `ruff check`
  confirm the driver is syntactically clean; `python play_scenario.py --help`
  exercises arg parsing without needing mido or a MIDI port (mido is imported
  lazily inside `run()`).
- **Runner (owner, per R10):** with loopMIDI's `poly-test` port and the MIDI
  Remote script loaded, `python play_scenario.py` plays the fixture and the
  probe JSONL lands at `POLY_PROBE_OUTPUT`.

## Cross-references

- `tests/cubase/midi-remote/JkDigital_PolyTest.js` — the MIDI Remote side of the
  protocol.
- `tests/cubase/fixtures/README.md` — the fixture this driver plays.
- `tests/cubase/compare_probe_golden.py` — diffs the resulting probe JSONL.
