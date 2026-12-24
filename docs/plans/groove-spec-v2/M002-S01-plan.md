# M002/S01 — A file becomes a piece, or a list of reasons

**Slice:** M002/S01 in `docs/plans/groove-spec-v2/ledger.md`
**Rows:** GV05, GV06, GV07, GV08
**Requirements:** `groove-spec-arrangements` in `openspec/changes/play-groove-spec-arrangements/`:
*Exact arrangement*, *Stated limits*, *A lane is one lane throughout*
**Classification:** architectural; [the design](M002-S01-design.md) was approved on 2026-12-24

## Task status

- [x] 1. No document runs the browser's engine out of memory
- [x] 2. `loadGroovePiece()` gives a piece, or every reason
- [ ] 3. A piece at every limit loads in the browser's engine

## Definition of Done

Copied verbatim from the slice:

- [x] One function turns a document with an arrangement into a piece with lane names and notices,
      or every reason it cannot
- [x] Nine passages, 65 entries and a piece over the greatest length are each refused with the
      need and the limit
- [ ] A piece at every limit loads in the browser's engine, which still renders afterwards
- [x] A person who loads an arrangement is still told that Poly does not play one

## Validation

| Token | Command |
|---|---|
| `format` | `pre-commit run --all-files` |
| `unit` | `cmake --build build --config Release --parallel && ctest --test-dir build --build-config Release --output-on-failure` |
| `engine-isolation` | `cmake -S . -B build-engine -DCMAKE_BUILD_TYPE=Release -DPOLY_ENGINE_ONLY=ON && cmake --build build-engine --parallel && ctest --test-dir build-engine --output-on-failure` |
| `rt-safety` | `bash scripts/check-realtime-safety.sh` |
| `webui-e2e` | `npm --prefix webui test` |
| `doc-discipline` | `bash scripts/check-doc-discipline.sh` |

## Task 1 — No document runs the browser's engine out of memory

**Files:** modify `engine/src/groove_spec.cpp`, `tests/groove_spec_tests.cpp`,
`webui/tests/spec-documents.mjs`, `webui/tests/spec-engine.spec.mjs`, `webui/poly_engine.js`,
`webui/poly_engine.wasm`, `docs/groove-spec-parameters.md`, `CHANGELOG.md`.

**Produces:** in `groove_spec.cpp`, `groovespec::Limits workLimits(const groovespec::Document&)`,
which task 2 uses.

1. `webui/tests/spec-documents.mjs`: add `heavyArrangement(passages, lanes)` and `heavyGroove(lanes)`.
   Every lane plays 65,536 pulses, all sounding.
2. `webui/tests/spec-engine.spec.mjs`: load `heavyArrangement(3, 8)`, `heavyArrangement(8, 8)` and
   `heavyGroove(24)`. Expect each to be refused as `too-much-work`, then the README to load and the
   sound of before to come back. See the test fail because the engine aborts.
3. `tests/groove_spec_tests.cpp`: expect the same refusals from `loadGrooveSpec()`, and expect a small
   arrangement to be refused still as an arrangement. See the first fail.
4. `engine/src/groove_spec.cpp`: read the document with `groovespec::read` before `perform`. For one
   with an arrangement or more than `kMaxLanes` lanes, `workLimits()` sets `maxWork` to 2^20. Pass
   it to `perform`. A document that does not read goes to `perform` as before, which reports it.
5. Rebuild with `bash scripts/build-wasm.sh`, copy the two files to `webui/`, and see all of it pass.
6. Say in `docs/groove-spec-parameters.md` what the limit is and why, and add a line to the changelog.
7. Run every token. Commit.

## Task 2 — `loadGroovePiece()` gives a piece, or every reason

**Files:** create `engine/include/poly/piece.h`, `tests/groove_piece_tests.cpp`; modify
`engine/include/poly/groove_spec.h`, `engine/src/groove_spec.cpp`, `tests/CMakeLists.txt`,
`docs/groove-spec-parameters.md`, `ARCHITECTURE.md`.

**Consumes:** `workLimits()`. **Produces**, for task 3 and for S02:

```cpp
// piece.h
inline constexpr int kMaxPassages = 8;
inline constexpr int kMaxPieceEntries = 64;
inline constexpr int kMaxPieceWholeNotes = 4096;
struct PieceEntry { int passage = 0; double startPpq = 0.0; double lengthPpq = 0.0; };
struct Piece {
    std::array<GrooveState, kMaxPassages> passages{};
    std::array<PieceEntry, kMaxPieceEntries> entries{};
    int passageCount = 0;
    int entryCount = 0;
    double lengthPpq = 0.0;
};
// groove_spec.h
struct LoadedPiece {
    std::unique_ptr<Piece> piece; // never null
    std::array<std::string, kMaxLanes> laneNames;
    std::vector<std::string> passageNames;
    std::vector<std::string> notices;
};
std::variant<LoadedPiece, std::vector<SpecRefusal>> loadGroovePiece(std::string_view document);
```

1. `tests/groove_piece_tests.cpp`, seen to fail first. Load the README's piece from groove-spec's own
   case, `arrangement-a8-b12-a4`, and compare passages, starts and lengths with its `expect`: starts
   0, 32 and 80 quarter notes, lengths 32, 48 and 16.
2. In the same file: eight passages, 64 entries and exactly 4,096 whole notes load; nine, 65 and one
   more pulse are refused with both numbers; one document over all three limits and with a triplet
   lane gives all four reasons; an unused ninth passage is refused; a document with no arrangement
   gives `no-arrangement`; nine lanes across two passages are refused.
3. In the same file: `kick` in two passages has one index, note and name; the lanes are in the order
   declared even when the first passage does not play the first of them; a lane that a passage does
   not play is inactive and keeps its note; a silent passage has no active lane; a long name gives
   one notice.
4. `piece.h` as above. In `groove_spec.cpp`, make `assignNotes` and `assignNames` take the lanes'
   names, so that both loaders use them, and write `loadGroovePiece()` as the design says. See the
   tests pass, with `loadGrooveSpec()`'s own tests unchanged.
5. Document the limits in `docs/groove-spec-parameters.md`, and the piece in `ARCHITECTURE.md`.
6. Run every token. Close GV05, GV06 and GV07. Commit.

## Task 3 — A piece at every limit loads in the browser's engine

**Files:** modify `engine/include/poly/wasm_api.h`, `engine/src/wasm_api.cpp`, `CMakeLists.txt`,
`webui/tests/spec-documents.mjs`, `webui/tests/spec-engine.spec.mjs`, `webui/poly_engine.js`,
`webui/poly_engine.wasm`.

**Consumes:** `loadGroovePiece()`. **Produces:** `int poly_load_piece(PolyContext, const uint8_t*,
int)`, 1 when it loaded. The piece stays in the context, and the refusals are read as those of
`poly_load_spec`.

1. `spec-documents.mjs`: add `pieceAtTheLimits()`: 8 passages, 8 lanes of 64 pulses with four accent
   levels, 64 entries, 4,096 whole notes, padded with spaces to 65,536 bytes.
2. `spec-engine.spec.mjs`, seen to fail first: load it twice through `poly_load_piece`, expect 1 each
   time, and expect the sound of before. Expect `poly_load_spec` to refuse it as an arrangement.
   Expect the heavy arrangements of task 1 to be refused by `poly_load_piece` as well.
3. Add the function and its export. Rebuild the browser's engine, copy it, and see the tests pass.
4. Measure the highest byte written in the engine's memory, as groove-spec M002/S01 did, for the
   piece at the limits and for the heavy arrangements. Put the figures in the evidence.
5. Run every token. Close GV08 and the slice. Commit.
