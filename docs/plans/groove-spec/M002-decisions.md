# M002 — decisions

Append-only. Every question asked while planning and executing M002, its answer, and
every choice made on the owner's behalf.

## 2026-12-23 — planning M002/S01

- **Q:** Do you approve the two M002 designs? — **A:** Approved both, `M002-S01-design.md` and
  `M002-S02-design.md`. This also confirms two proposals of the change's design: a loaded spec
  becomes an ordinary groove without its formulas, and loading replaces only the active scene,
  with one step back.
- **Q:** What should loading do while Morph is selected? — **A:** Refuse and say why. The
  person is told to choose scene A or B first, and nothing changes.
- **Q:** How long should "Go back" be offered? — **A:** Until the panel is closed, another spec
  loads, or a preset is applied to that scene. It survives edits, and going back discards them.
- **Decision:** the loader refuses a document over 64 KB, with kind `too-large` — **Why:** in the
  16 MB engine 64 KB of the worst text needs about 8 MB, and 128 KB of it stopped the engine
  for good. groove-spec's work limit does not cover this, because reading comes first.
- **Decision:** S01 also changes `webui/wasm-host.js` — **Why:** row PS18 compares lane names, and
  in the browser those are kept in the page, not in the engine.
- **Decision:** `wasm-freshness` is recorded as run but cannot pass before this milestone
  deploys — **Why:** it compares the committed engine with the deployed one. Central-africa's
  M006/S02 met the same limit. The proof here is a browser test against the committed engine.

## 2026-12-23 — planning M002/S02

- **Q:** Where should a person choose a spec file? — **A:** A `Load` button in the header, beside
  Note Map. Dropping a file works anywhere on the window.
- **Decision:** both new actions join the bridge schema now, marked as web-only in the C++
  contract test — **Why:** the schema describes every action the interface can send. M003 gives
  them a native handler and removes the mark.
- **Decision:** S02 also runs `unit` — **Why:** that contract test is C++, and the slice's own
  tokens would not run it.

## 2026-12-23 — executing M002/S01

- **Judgment call:** loading into a scene and going back are functions of the engine library,
  `loadGrooveSpecIntoScene` and `undoGrooveSpec`, which the WebAssembly entry points call —
  **Why:** a test can then compare whole scenes by the bytes they save, and the plugin can use
  the same rules in M003.
- **Judgment call:** the browser tests' server is replaced by `webui/tests/static-server.py`, in
  its own commit — **Why:** `webui-e2e` could not pass reliably. Unchanged `main` failed one to
  three tests in each of three full runs, because `python3 -m http.server` queues only five
  connections and drops the rest; CI hid it by retrying. With a longer queue, and nothing else
  changed, `main` passed four runs of four.

## 2026-12-23 — executing M002/S02

- **Finding, not fixed here:** the browser preview draws a rotated Euclidean lane turned the
  wrong way. A `.mid` with hits on eighths 0, 2, 4, 5 and 7 sounds on them and is drawn on 1, 2,
  4, 6 and 7. `readLaneFromWasm` works the pattern out itself instead of asking the engine.
  `main` does the same. Loaded specs are not affected: their lanes are fixed patterns, which the
  page does read from the engine. The owner decides where the fix goes.
- **Judgment call:** Space on `Load`, `Go back` and `Close` presses the button — **Why:** the page
  takes Space for Play and Stop everywhere, which would have made these buttons answer only to
  Enter.

## 2026-12-24 — reviewing M002

- **Correction:** the finding above about the browser preview's drawing gives the wrong cause.
  Rotation is right. The page works patterns out with the formula the engine used before M068,
  which often starts the same rhythm on a different step, so lanes with no rotation are affected
  too: 57 lanes in 39 of the 56 factory presets. Raised as #427, and not fixed in M002.
- **Finding, not tested:** while a scene chain plays, ordinary edits in the preview may go to the
  scene the chain is on instead of the selected one. Seen by reading the code. Loading a spec
  does not do this.
