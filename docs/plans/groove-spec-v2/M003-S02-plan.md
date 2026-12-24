# M003/S02 — A person loads a piece and follows it

**Slice:** M003/S02 in `docs/plans/groove-spec-v2/ledger.md`
**Rows:** GV20, GV21, GV22, GV23
**Requirements:** `groove-spec-arrangements` in `openspec/changes/play-groove-spec-arrangements/`:
*A piece can be followed*, *A chosen start*, *The end of a piece*, *The same piece in both places*;
`groove-spec-performance`: *Declared capabilities*
**Classification:** architectural; [the design](M003-S02-design.md) was approved on 2026-12-24

## Task status

- [x] 1. The engine says where a piece is, and describes it
- [x] 2. The plugin tells the page, and takes its choices
- [x] 3. The browser's host does the same
- [x] 4. The page shows a piece
- [ ] 5. Poly declares arrangements, and both hosts give the same results
- [ ] 6. The view is looked at, broken on purpose and documented

## Definition of Done

Copied verbatim from the slice:

- [ ] A person loads the README's piece by dropping or choosing it, in the preview and the plugin,
      and hears it
- [ ] The page shows the passages, the order and lengths, the lanes of each, and the entry that is
      playing
- [ ] The start and repeat can be set by mouse and keyboard
- [ ] No control that would edit a passage is offered while a piece is shown
- [ ] Poly declares arrangements, and the shared test set gives the same notes or reasons in both
      places

## Validation

| Token | Command |
|---|---|
| `format` | `pre-commit run --all-files` |
| `unit` | `cmake --build build --config Release --parallel && ctest --test-dir build --build-config Release --output-on-failure` |
| `webui-e2e` | the command `.jk/validations.yml` gives it |
| `e2e` | the command `.jk/validations.yml` gives it; afterwards restore `webui/poly_engine.{js,wasm}` |
| `guards` | `bash scripts/check-guards.sh` |
| `doc-discipline` | `bash scripts/check-doc-discipline.sh` |

Every task also runs `jk-standards ledger`, appends to `evidence/M003-S02.md`, and commits by path
with the trailers `Plan:`, `Slice:` and `Rows:`.

## What the page is told

Three members join the `state` message. A host without them has no pieces, and the button is off.

| Member | Holds |
|---|---|
| `piece` | `null`, or `label`, `lengthPpq`, `laneNames`, `passages` (`name`, `barPpq`, 0 for no meter, and `lanes`, each with `lane`, `subdivision`, `pattern`, `accents`), `entries` (`passage`, `lengthPpq`) |
| `plays` | `"scenes"` or `"piece"` |
| `pieceStart` | `bar`, `ppq`, `repeat` |

While a piece is chosen, `frame` has `piece`: `where` (`"before"`, `"playing"` or `"ended"`), `entry`,
`pass`, and `ppq`, the quarter notes into the entry. A `specResult` says with `piece` whether it was
about a piece. Three actions join: `choosePiece` `{}`, `setPieceStart` `{bar}`, `setPieceRepeat` `{on}`.

## Task 1 — The engine says where a piece is, and describes it

**Rows:** GV21. **Files:** `engine/include/poly/piece.h`, `engine/src/piece.cpp`,
`engine/include/poly/piece_json.h` and `engine/src/piece_json.cpp` (new), `CMakeLists.txt`,
`plugin/source/webui/bridge_serialization.{h,cpp}` (its `escapeJsonString()` moves to the engine),
`tests/piece_render_tests.cpp`, `tests/groove_piece_tests.cpp`.

**Produces:**

```cpp
struct PiecePosition {                                                              // piece.h
    enum class Where { Before, Playing, Ended };
    Where where = Where::Before; int entry = 0; int64_t pass = 0; double ppq = 0.0;
};
PiecePosition piecePositionAt(const Piece&, const PiecePlayback&, double songPpq);
std::string escapeJsonString(const std::string&);                                   // piece_json.h
std::string pieceToJson(const LoadedPiece&, const std::string& label);              // "null" for none
std::string piecePositionToJson(const PiecePosition&);
```

1. Tests, seen to fail: at every note `renderPiece()` gives, in every pass, the position names the
   entry whose passage holds that note; just before and at each edge; before the start; after the end
   with repeat off and on; the JSON of a piece with a 7/8 passage, a silent lane and a name with
   markup.
2. Implement, with one function for where an entry starts, used by both.

**Check:** `unit`.

## Task 2 — The plugin tells the page, and takes its choices

**Rows:** GV21, GV22. **Files:** `plugin/source/ui_snapshot.h`, `processor.cpp`,
`controller_base.{h,cpp}`, `webui/bridge_serialization.{h,cpp}`, `webui/web_ui_view.cpp`,
`webui/bridge.schema.json`, `webui/bridge-schema.md` (generated), `webui/plugin-host.js`,
`webui/host-iface.js`, `tests/bridge_contract_tests.cpp`, `tests/host/piece_host_tests.cpp`.

**Produces:** `UISnapshot::songPpq`; on the controller, `choosePiece(bool)`, `setPieceStart(int bar)`,
`setPieceRepeat(bool)`, `pieceJson()` (kept until the piece or a name changes) and `pieceFrameJson()`.

1. Tests, seen to fail: a start chosen in 7/8 is fixed there, and does not move when the time
   signature changes or repeat is set; each choice is heard in the notes and marks the project as
   changed; choosing scene or piece is one edit the host can record; the frame follows the song past
   128 beats; every message matches the schema.
2. Implement. Selecting A, B or Morph also chooses the scenes.

**Check:** `unit`, `guards`.

## Task 3 — The browser's host does the same

**Rows:** GV21, GV22. **Files:** `engine/src/wasm_api.cpp`, `engine/include/poly/wasm_api.h`,
`CMakeLists.txt`, `webui/wasm-host.js`, `webui/poly_engine.{js,wasm}`, `tests/wasm_api_spec_tests.cpp`,
`webui/tests/piece-playback.spec.mjs`.

**Produces:** `poly_piece_json(ctx)`, `poly_piece_position_json(ctx, songPpq)`, and the three members,
the frame and the three actions of the table above.

1. Tests, seen to fail: the state holds the piece; each action is heard in the notes; the frame's
   entry changes at an edge.
2. Implement, rebuild the engine with the repo's script, stage the two files by path.

**Check:** `unit`, `webui-e2e`.

## Task 4 — The page shows a piece

**Rows:** GV21, GV22. **Files:** `webui/piece-view.js` (new), `webui/index.html`, `webui/ui.js`,
`webui/ui.css`, `plugin/CMakeLists.txt`, `site/package.json`, `webui/README.md`,
`webui/tests/piece-view.spec.mjs` (new).

**Produces:** `window.PolyPieceView.create(host, section)`, giving `{ render(state), frame(frame) }`.

1. Browser tests, seen to fail: the README's piece is dropped, and chosen as a file; entries, lengths,
   lanes and steps are as written; the marked entry changes as the song crosses an edge; choosing an
   entry shows its passage until the next one starts; start and repeat are set by mouse and by
   keyboard and heard; Tab reaches no control outside the header, the panel and the piece's own; A, B
   and Morph bring the lanes back; a MIDI file is refused with a reason; a long piece, long names and
   a narrow window fit.
2. Implement.

**Check:** `webui-e2e`.

## Task 5 — Poly declares arrangements, and both hosts give the same results

**Rows:** GV20, GV23. **Files:** `engine/src/groove_spec.cpp`, `engine/include/poly/groove_spec.h`,
`tests/groove_spec_tests.cpp`, `tests/fixtures/groove-spec-set.json`, `groove-spec-set.expected.json`,
`tests/host/groove_spec_host_tests.cpp`, `webui/tests/spec-parity.spec.mjs`,
`docs/groove-spec-parameters.md`.

1. Tests, seen to fail: the declaration says `arrangement`; the shared set holds the README's piece, a
   7/8 passage between two in 4/4, a piece past each of the three limits and one with a pulse Poly
   lacks; both hosts give the same description, first notes or reasons.
2. Implement. `loadGrooveSpec()` still refuses a document with an arrangement, as it gives a groove.

**Check:** `unit`, `webui-e2e`.

## Task 6 — The view is looked at, broken on purpose and documented

**Rows:** all. **Files:** `docs/ui-guide.md`, `docs/groove-spec-parameters.md`, `docs/engine-spec.md`,
`ARCHITECTURE.md`, `evidence/M003-S02.md`, the ledger.

1. Look at the page with a short piece, one of 64 entries and a narrow window, and mend what is wrong.
2. Break the position, the start and the hiding of the lanes, and see tests fail.
3. Write the documents and close the rows. **Then pause**: install a test build for the owner, with
   the present plugin kept as a backup, and give the preview.

**Check:** every token of the slice.
