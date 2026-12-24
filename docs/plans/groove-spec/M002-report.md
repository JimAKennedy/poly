# M002 — The web preview loads a spec

**Review-gate report.** Generated from the ledger, `git log`, the evidence files and
`M002-decisions.md`. `/jk:ship` is the next step, and it is the owner's to take.

**Vision:** A person with a spec file hears it in the browser, reads why if it is refused,
and can put back what they had.

**Branch:** `milestone/M002-preview-loads-specs`, on this machine only ·
**Ledger:** `docs/plans/groove-spec/ledger.md`

## The result

In the web preview a person can press `Load`, or drop a file anywhere on the page, and hear a
groove spec. The README's groove gives kick, snare and hat with exactly the hits and accents
the README lists. The 77-pulse sieve is refused with "Lane 'sieve' needs a period of 77 pulses;
this engine's limit is 64". `Go back` restores the scene the spec replaced, with its lane names.

To try it: run `python3 -m http.server --directory webui`, open `index.html?host=wasm` on the
port it prints, and drop a file.

## Slices

| Slice | Title | Rows | Status |
|---|---|---|---|
| M002/S01 | The WebAssembly engine loads a spec and can go back | PS17–PS20 | done |
| M002/S02 | A person loads a file and reads what happened | PS21–PS23 | done |

## Look at these twice

1. **Files over 64 KB are refused.** This limit is new. In the browser's 16 MB engine 128 KB of
   awkward text stopped the engine for good. The largest piece of music among groove-spec's own
   cases is about 5 KB. The plugin will have the same limit, so both give the same answer.
2. **The engine the page downloads more than doubles**, from 201 KB to 439 KB, or from about
   57 KB to 135 KB compressed. That is the loader and groove-spec's evaluator.
3. **The panel covers the lane names until it is closed, and closing it ends `Go back`.** This is
   the approved design, but it is worth trying by hand.
4. **`wasm-freshness` fails until this deploys**, as in central-africa's M006. It compares the
   committed engine with the deployed site's. Rebuilding from this branch's source gave the
   committed `poly_engine.wasm` byte for byte.
5. **The browser tests have a new server script**, in a commit of its own. The old one dropped
   connections, and unchanged `main` failed one to three tests in each of three full runs. CI hid
   that by retrying.
6. **Nothing has run on Linux or Windows yet.** That happens when the pull request opens.

## Found and left alone

- **The preview draws some Euclidean lanes on the wrong steps** (#427). The page works patterns
  out with a formula the engine has retired, so 57 lanes in 39 of the 56 factory presets differ.
  The sound is right. `main` does the same, and loaded specs are not affected.
- **Edits while a scene chain plays may reach the wrong scene.** This was seen by reading the
  code and has not been tested. Loading a spec does not do this.

## Definition of done

**M002/S01**

- [x] The WebAssembly engine loads a document from bytes, returning the groove's lane
      names and notices or every refusal
- [x] A refused document changes nothing, and going back restores the previous groove
      exactly
- [x] The other scene and the scene chain are unchanged by a load
- [x] A document at the work limit does not stop the engine from rendering afterwards
- [x] The committed WebAssembly engine contains the loader

**M002/S02**

- [x] A person can drop a spec file on the preview, or choose one, and hear it
- [x] Every refusal is shown in words with its lane or its place in the file
- [x] Going back is offered after a load, and works by keyboard as well as by mouse
- [x] Dropping a `.mid` on a lane still works as before
- [x] A loaded lane can be edited like any other

## Validation

| Slice | Tokens | Result |
|---|---|---|
| S01 | `format`, `unit`, `engine-isolation`, `webui-e2e`, `doc-discipline`, `wasm-freshness` | all exit 0, but for `wasm-freshness`: exit 1 until deployed |
| S02 | `format`, `webui-e2e`, `site-unit`, `e2e`, `guards`, `doc-discipline` | all exit 0 |

On the last commit: 783 tests in the full build, 438 browser tests and 443 site unit tests
passed, with the 224 tests of `e2e`. S01 also ran the 649 tests of the build without the VST3 SDK.
S02 also ran `unit`, because one contract test is C++.

## Traceability

- docs(plans): plan groove-spec M002, the web preview loads a spec — M002/S01 (PS17, PS18, PS19, PS20)
- feat(engine): refuse a groove spec over 64 KB — M002/S01 (PS17)
- feat(engine): load a groove spec into a scene, and go back — M002/S01 (PS18, PS19, PS20)
- test(webui): stop the test server dropping connections — M002/S01 (PS17)
- feat(webui): the committed WebAssembly engine loads a groove spec — M002/S01 (PS17, PS18, PS20)
- feat(webui): every host knows loadSpec and undoSpec — M002/S02 (PS21)
- feat(webui): drop or choose a groove spec, and hear it — M002/S02 (PS21)
- feat(webui): say why a groove spec was refused, and offer to go back — M002/S02 (PS22)
- test(webui): a loaded lane can be edited, and the edit is heard — M002/S02 (PS23)

Commits with no slice: none. This report's own commit is not listed.

## Decisions

Copied from `M002-decisions.md`.

Append-only. Every question asked while planning and executing M002, its answer, and
every choice made on the owner's behalf.

### 2026-12-23 — planning M002/S01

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

### 2026-12-23 — planning M002/S02

- **Q:** Where should a person choose a spec file? — **A:** A `Load` button in the header, beside
  Note Map. Dropping a file works anywhere on the window.
- **Decision:** both new actions join the bridge schema now, marked as web-only in the C++
  contract test — **Why:** the schema describes every action the interface can send. M003 gives
  them a native handler and removes the mark.
- **Decision:** S02 also runs `unit` — **Why:** that contract test is C++, and the slice's own
  tokens would not run it.

### 2026-12-23 — executing M002/S01

- **Judgment call:** loading into a scene and going back are functions of the engine library,
  `loadGrooveSpecIntoScene` and `undoGrooveSpec`, which the WebAssembly entry points call —
  **Why:** a test can then compare whole scenes by the bytes they save, and the plugin can use
  the same rules in M003.
- **Judgment call:** the browser tests' server is replaced by `webui/tests/static-server.py`, in
  its own commit — **Why:** `webui-e2e` could not pass reliably. Unchanged `main` failed one to
  three tests in each of three full runs, because `python3 -m http.server` queues only five
  connections and drops the rest; CI hid it by retrying. With a longer queue, and nothing else
  changed, `main` passed four runs of four.

### 2026-12-23 — executing M002/S02

- **Finding, not fixed here:** the browser preview draws a rotated Euclidean lane turned the
  wrong way. A `.mid` with hits on eighths 0, 2, 4, 5 and 7 sounds on them and is drawn on 1, 2,
  4, 6 and 7. `readLaneFromWasm` works the pattern out itself instead of asking the engine.
  `main` does the same. Loaded specs are not affected: their lanes are fixed patterns, which the
  page does read from the engine. The owner decides where the fix goes.
- **Judgment call:** Space on `Load`, `Go back` and `Close` presses the button — **Why:** the page
  takes Space for Play and Stop everywhere, which would have made these buttons answer only to
  Enter.

### 2026-12-24 — reviewing M002

- **Correction:** the finding above about the browser preview's drawing gives the wrong cause.
  Rotation is right. The page works patterns out with the formula the engine used before M068,
  which often starts the same rhythm on a different step, so lanes with no rotation are affected
  too: 57 lanes in 39 of the 56 factory presets. Raised as #427, and not fixed in M002.
- **Finding, not tested:** while a scene chain plays, ordinary edits in the preview may go to the
  scene the chain is on instead of the selected one. Seen by reading the code. Loading a spec
  does not do this.
