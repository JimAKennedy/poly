# M003/S03 — A passage goes to a scene, and a piece goes to MIDI

**Slice:** M003/S03 in `docs/plans/groove-spec-v2/ledger.md`
**Rows:** GV25, GV26, GV27
**Requirements:** `openspec/changes/play-groove-spec-arrangements/`: `groove-spec-arrangements`,
*Copying a passage to a scene* and *Exporting a piece*; `groove-spec-loading`, *One step back* and
*A loaded spec is an ordinary groove*
**Classification:** bounded; [the design](M003-S03-S04-design.md) was approved on 2026-12-24

## Task status

- [x] 1. The engine copies a passage, and writes a piece as MIDI
- [x] 2. The plugin does both
- [x] 3. The page offers both, and the browser's host copies
- [x] 4. It is looked at, broken on purpose and documented

## Definition of Done

Copied verbatim from the slice:

- [x] A person copies a passage to scene A or B, and edits and hears it there, with the piece
      unchanged
- [x] Exporting with a piece chosen writes the whole piece once, at its own length
- [x] Exporting with the scenes chosen writes what it wrote before

## Validation

| Token | Command |
|---|---|
| `format` | `pre-commit run --all-files` |
| `unit` | `cmake --build build --config Release --parallel && ctest --test-dir build --build-config Release --output-on-failure` |
| `webui-e2e` | the command `.jk/validations.yml` gives it |
| `e2e` | the command `.jk/validations.yml` gives it; afterwards restore `webui/poly_engine.{js,wasm}` |
| `guards` | `bash scripts/check-guards.sh` |
| `doc-discipline` | `bash scripts/check-doc-discipline.sh` |

Every task also runs `jk-standards ledger`, appends to `evidence/M003-S03.md`, and commits by path
with the trailers `Plan:`, `Slice:` and `Rows:`.

## Task 1 — The engine copies a passage, and writes a piece as MIDI

Files: `engine/include/poly/groove_spec.h`, `engine/src/groove_spec.cpp`,
`engine/include/poly/offline_render.h`, `engine/src/offline_render.cpp`,
`engine/include/poly/smf_writer.h`, `engine/src/smf_writer.cpp`; tests in
`tests/groove_piece_tests.cpp` and `tests/offline_render_tests.cpp`. Closes nothing alone.

Produces:

- `bool copyPassage(SceneState& scenes, const LoadedPiece& held, SpecUndo& undo, int passage, int scene)`.
  The scene, 0 for A and 1 for B, becomes the passage and is selected, and the scenes are chosen. What
  it replaced goes to `undo` as for a loaded groove, so `undoSpecDocument()` needs no change. False,
  and nothing changed, without a piece or with an index out of range.
- `std::vector<uint8_t> renderPieceToSMF(const Piece&, const std::array<std::string, kMaxLanes>& laneNames, double tempo)`:
  one track for each lane that plays, with the lane's own name; every entry once from quarter note 0.
  It steps in fixed quarter-note blocks, so a slow tempo does not make a long piece slow to write.
- `writeMultiTrackSMF(..., double endPpq = 0.0)`: the first track ends there, so that silence at the end
  of a piece is part of the file. With 0 the bytes are what they were.

1. Tests, seen to fail. Every passage of the README's piece to each scene: the scene renders the
   passage's notes, the other scene and the piece are unchanged, going back restores the scene and the
   choice, and bad indices change nothing. The README's piece as a file: its notes are those
   `renderPiece()` gives, its tracks have its names, and its first track ends at quarter note 96. A
   piece longer than 256 bars is complete. A piece that ends in silence keeps its length.
2. Implement.
3. `unit`; the longest piece Poly reads is timed. Commit.

## Task 2 — The plugin does both

Files: `plugin/source/controller_base.{h,cpp}`, `plugin/source/webui/web_ui_view.cpp`,
`plugin/source/webui/bridge_serialization.cpp` only if the result needs it; tests in
`tests/host/piece_host_tests.cpp`. Consumes task 1.

- `SpecResult copyPassage(int passage, int scene)` in the controller. The scene is chosen by an edit of
  its parameter, as a click on A or B is, and otherwise it follows `loadSpec()` for a groove: names,
  label, undo, one message for the whole scene.
- `std::vector<uint8_t> renderExport(int laneFilter) const` in the controller, which writes the piece if
  it plays and the scenes otherwise. `renderCurrentPatternSmf()` calls it. Tempo is the song's.
- The action `copyPassage {passage, scene}`, answered by a `specResult` with the action `copy`. A
  piece's suggested file name is made from its label, with no seed.

1. Tests, seen to fail: after a copy the plugin plays the passage's notes, the host's parameters show
   the scene, its lanes have the piece's names, and the piece is unchanged when chosen again; an edited
   step is heard; going back restores the scene, label, names and choice; the export with the piece
   chosen is `renderPieceToSMF()`'s, whatever the start and repeat, and with the scenes chosen is
   `renderPatternToSMF()`'s byte for byte.
2. Implement.
3. `unit`, `guards`. Commit.

## Task 3 — The page offers both, and the browser's host copies

Files: `webui/bridge.schema.json`, `webui/bridge-schema.md` (generated), `webui/host-iface.js`,
`webui/index.html`, `webui/piece-view.js`, `webui/ui.js`, `webui/ui.css`, `webui/wasm-host.js`,
`engine/src/wasm_api.cpp`, `CMakeLists.txt`, `webui/poly_engine.{js,wasm}`; tests in
`webui/tests/piece-view.spec.mjs`. Consumes tasks 1 and 2. Closes GV25 and GV26.

- `poly_copy_passage(ctx, passage, scene)`, and the host gives the scene and the selection to the
  engine that is heard.
- **Copy to A** and **Copy to B** beside the shown passage's name. Afterwards the scene's button has the
  focus, and the panel says what was copied and offers **Go back**.
- The Export button's tooltip says that it saves the whole piece while one is chosen.

1. Tests, seen to fail: copy by mouse and by keyboard; the lanes show the passage with its names; a step
   switched on there is in the heard engine's notes; the piece is the same when chosen again; Go back;
   a copy while the song plays.
2. Implement, and build the WebAssembly.
3. `webui-e2e`, `unit`, `guards`. Commit.

## Task 4 — It is looked at, broken on purpose and documented

Files: `docs/ui-guide.md`, `docs/groove-spec-parameters.md`, `docs/engine-spec.md`, the ledger, this
plan. Closes GV27.

1. Look at the page at 1160 and 560 wide.
2. Break on purpose, each noticed by a test: the copy into the other scene, the selection not given to
   the heard engine, the export cut at 256 bars, the end of the file left out, the choice ignored by the
   export.
3. Document. Run every token above and record it. Close the rows, the definition of done and the slice.
