# M003/S01 — The plugin and the browser's engine hold and play a piece

**Slice:** M003/S01 in `docs/plans/groove-spec-v2/ledger.md`
**Rows:** GV14, GV15, GV16, GV17, GV18, GV19
**Requirements:** `groove-spec-arrangements` in `openspec/changes/play-groove-spec-arrangements/`:
*A piece stands beside the scenes*, *A piece is saved with the project*, *No note is left sounding*,
*A piece is safe on the audio thread*; `groove-spec-loading`: *One step back*, *Loading replaces the
active scene only*
**Classification:** architectural; [the design](M003-S01-design.md) was approved on 2026-12-24

## Task status

- [x] 1. One function loads any document, and one goes back
- [x] 2. Saved state holds a piece
- [x] 3. The plugin's audio thread plays a piece
- [x] 4. The plugin's controller loads, saves and undoes a piece
- [x] 5. The browser's engine and host do the same
- [ ] 6. The cost is measured, and the documents agree

## Definition of Done

Copied verbatim from the slice:

- [ ] The plugin and the browser's engine play a piece with the notes M002 proved, and a separate
      switch chooses it or the scenes
- [ ] Saving and restoring keeps the piece, its start, its repeat and the choice
- [ ] State saved by earlier versions loads and renders as before, and so does automation of the
      scene selector
- [ ] Going back restores what a load replaced, for every pairing of groove and piece
- [ ] No piece is copied on the audio thread in every block

## Validation

| Token | Command |
|---|---|
| `format` | `pre-commit run --all-files` |
| `unit` | `cmake --build build --config Release --parallel && ctest --test-dir build --build-config Release --output-on-failure` |
| `rt-safety` | `bash scripts/check-realtime-safety.sh` |
| `webui-e2e` | the command `.jk/validations.yml` gives it |
| `guards` | `bash scripts/check-guards.sh` |
| `doc-discipline` | `bash scripts/check-doc-discipline.sh` |

Every task also runs `jk-standards ledger`, appends to `evidence/M003-S01.md`, and commits by path
with the trailers `Plan:`, `Slice:` and `Rows:`.

## Task 1 — One function loads any document, and one goes back

**Rows:** GV16, GV17. **Files:** `engine/include/poly/piece.h`, `scene.h`, `groove_spec.h`,
`engine/src/groove_spec.cpp`, `tests/groove_piece_tests.cpp`, `tests/wasm_api_spec_tests.cpp`, and the
callers in `engine/src/wasm_api.cpp` and `plugin/source/controller_base.cpp`.

**Produces:**

```cpp
struct PieceSettings { bool chosen = false; PiecePlayback playback{}; };      // piece.h
struct SceneState { /* as before */ PieceSettings piece{}; };                 // scene.h
struct LoadedPiece {                                                          // groove_spec.h
    std::shared_ptr<const Piece> piece;            // null when a host holds none
    std::array<std::string, kMaxLanes> laneNames;
    std::vector<std::string> passageNames;
    std::vector<double> passageBarPpq;             // a bar of each passage, 0 with no meter
    std::vector<std::string> notices;
};
struct SpecUndo { int scene = -1; GrooveState groove; bool isPiece = false; LoadedPiece piece; bool chosen = false; };
SpecOutcome loadSpecDocument(SceneState&, LoadedPiece& held, SpecUndo&, std::string_view document);
bool undoSpecDocument(SceneState&, LoadedPiece& held, SpecUndo&);
```

They replace `loadGrooveSpecIntoScene()` and `undoGrooveSpec()`. `SpecOutcome` gains
`bool isPiece`.

1. Tests, seen to fail: a piece loads, is chosen, and leaves both scenes, the chain, start and repeat
   alone; a groove loaded while a piece is chosen chooses the scenes and leaves the piece; a refused
   document changes nothing; a piece loads under Morph and a groove does not; each of the four
   pairings, and a piece over none, goes back exactly, once.
2. `loadSpecDocument()` tries `loadGroovePiece()` first, and takes the groove's way only when the one
   refusal is `no-arrangement`.
3. `passageBarPpq` comes from the meter in force in each passage. A test holds 4/4, 7/8 and none.

**Check:** `unit`.

## Task 2 — Saved state holds a piece

**Row:** GV15. **Files:** `engine/include/poly/state_io.h`, `state_io_envelope.h`, `sanitize.h`,
`engine/src/sanitize.cpp`, `tests/state_migration_tests.cpp`, `tests/fuzz/`.

**Produces:** `kPieceStateVersion = 23`; `writeSceneState(write, scene, version, const Piece* = nullptr)`;
`readSceneState(read, scene, Piece* = nullptr)`; `bool sanitizePiece(Piece&)`, false when it cannot be
made safe; `sanitizePieceSettings(PieceSettings&)`.

1. Tests, seen to fail: a piece at every limit comes back equal, with its settings; version 22 bytes
   load with no piece and the scenes chosen, and render the same; a reader that asks for no piece
   still reads the scenes; a bad count, passage, length or a cut-off end drops the piece and keeps the
   scenes; entry starts are worked out again; settings out of range or not numbers are made safe.
2. The settings follow the chain, then the count of passages (0 for none) and entries, the passages as
   groove bodies, and each entry's passage and length.
3. The state fuzzer reads and renders a piece too, and its seeds hold one.

**Check:** `unit`.

## Task 3 — The plugin's audio thread plays a piece

**Rows:** GV14, GV18, GV19. **Files:** `plugin/source/plugids.h`, `processor.h`, `processor.cpp`,
`controller_base.cpp`, `tests/host/poly_test_host.{h,cpp}`, `tests/host/piece_host_tests.cpp` (new),
`tests/CMakeLists.txt`.

**Consumes:** tasks 1 and 2. **Produces:** `ParamIDs::kPlaysPiece = 502`, a two-value automatable
parameter named *Plays*; the messages `PieceUpdate` (piece and settings) and `PieceSettingsUpdate`.

1. Tests, seen to fail: with a piece chosen the plugin's notes are those of `renderPiece()` in random
   blocks; the parameter switches between it and the scenes; with no piece the scenes play; the three
   values of the scene selector do what they did, with and without a piece; every note-on has a
   note-off across entries, at the end, at a switch and at a stop; a piece is replaced during playback
   from a second thread, and no block mixes two; a project's piece survives `getState()` and
   `setState()`; `sizeof(SceneState)` stays below 40,000 bytes.
2. A piece waits in a `HostToRTSlot`, and is played from the place the audio thread owns, with a
   pointer and no copy. It carries a number from `wholesSent_`, as scenes do.
3. `savedPiece_`, written in `notify()` and `setState()` and read in `getState()`, belongs to the
   message thread.
4. While a piece plays the chain, morph, macros and Fill Now are skipped.

**Check:** `unit`, `rt-safety`.

## Task 4 — The plugin's controller loads, saves and undoes a piece

**Rows:** GV15, GV16, GV17. **Files:** `plugin/source/controller_base.{h,cpp}`,
`tests/host/piece_host_tests.cpp`, `tests/fixtures/groove-spec-set.expected.json`.

**Produces:** `loadSpec()` and `undoSpec()` for both kinds, `SpecResult::isPiece`, `heldPiece()`,
`pieceLabel()`, `sendPiece()`, `sendPieceSettings()`, controller state version 4.

1. Tests, seen to fail: every pairing loads and goes back, heard in the notes; a groove loaded while a
   piece is chosen is heard; lane names of the scenes are untouched by a piece; the full project keeps
   piece, names, label, start, repeat and choice; controller state of version 3 loads; the host is
   told of changed values and records no edit.

**Check:** `unit`.

## Task 5 — The browser's engine and host do the same

**Rows:** GV14, GV16, GV17, GV19. **Files:** `engine/src/wasm_api.cpp`, `engine/include/poly/wasm_api.h`,
`CMakeLists.txt`, `webui/wasm-host.js`, `webui/poly_engine.{js,wasm}`, `tests/wasm_api_spec_tests.cpp`,
`webui/tests/piece-playback.spec.mjs` (new), `webui/tests/spec-engine.spec.mjs`.

**Produces:** `poly_load_spec()` takes either kind and replaces `poly_load_piece()`;
`poly_piece_loaded`, `poly_piece_chosen`, `poly_choose_piece`, `poly_set_piece_playback`,
`poly_copy_piece(dst, src)`.

1. C++ tests, seen to fail: `poly_render()` gives the notes of `renderPiece()`; the choice, start and
   repeat are obeyed; a copied piece outlives its source.
2. Rebuild the engine with the repo's script, and stage the two files by path.
3. Browser tests, seen to fail: a piece is loaded, chosen, heard and undone while it plays, and every
   note has an end; the scenes play as before.

**Check:** `unit`, `webui-e2e`.

## Task 6 — The cost is measured, and the documents agree

**Row:** GV18. **Files:** `ARCHITECTURE.md`, `docs/engine-spec.md`, `docs/groove-spec-parameters.md`,
`evidence/M003-S01.md`, the ledger.

1. Time `process()` in the plugin with the scenes, and with a piece at every limit, and record both.
2. Break the work and see tests fail: copy a piece late, skip the settings, forget the choice on undo.
3. Say in the documents how a piece is held, exchanged and saved. Close the rows.

**Check:** every token of the slice.
