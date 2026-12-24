# M002/S02 — The piece renders exactly from any position

**Slice:** M002/S02 in `docs/plans/groove-spec-v2/ledger.md`
**Rows:** GV09, GV10, GV11, GV12, GV13
**Requirements:** `groove-spec-arrangements` in `openspec/changes/play-groove-spec-arrangements/`:
*Exact arrangement*, *The song position decides*, *No note is left sounding*, *A chosen start*,
*The end of a piece*, *A piece is safe on the audio thread*
**Classification:** architectural; [the design](M002-S02-design.md) was approved on 2026-12-24

## Task status

- [ ] 1. Every arrangement case renders exactly
- [ ] 2. The song position decides, with a start and a repeat
- [ ] 3. The limits are reported to groove-spec, and the documents agree

## Definition of Done

Copied verbatim from the slice:

- [ ] Of the 26 cases that need an arrangement and use Poly's pulses, 23 render exactly and three
      are refused for their length; the test asserts both counts
- [ ] Random block sizes and random starting points give the notes that one pass from the start
      gives, with repeat off and on
- [ ] The test fails when an entry's start, a cut-off or one accent is altered
- [ ] groove-spec has an issue for anything awkward found, its undeclared limits included

## Validation

| Token | Command |
|---|---|
| `format` | `pre-commit run --all-files` |
| `unit` | `cmake --build build --config Release --parallel && ctest --test-dir build --build-config Release --output-on-failure` |
| `engine-isolation` | `cmake -S . -B build-engine -DCMAKE_BUILD_TYPE=Release -DPOLY_ENGINE_ONLY=ON && cmake --build build-engine --parallel && ctest --test-dir build-engine --output-on-failure` |
| `rt-safety` | `bash scripts/check-realtime-safety.sh` |
| `doc-discipline` | `bash scripts/check-doc-discipline.sh` |

## Task 1 — Every arrangement case renders exactly

**Files:** create `engine/src/piece.cpp`; modify `engine/include/poly/piece.h`,
`engine/CMakeLists.txt`, `scripts/check-realtime-safety.sh`,
`tests/groove_spec_conformance_tests.cpp`.

**Consumes:** `Piece` and `loadGroovePiece()` from S01. **Produces:**

```cpp
struct PiecePlayback {
    int startBar = 1;          // counted from 1
    double barPpq = 4.0;       // the length of a bar when startBar was chosen
    bool repeat = false;
    double startPpq() const { return (startBar - 1) * barPpq; }
};
void renderPiece(const TransportContext& tc, const Piece& piece, const PiecePlayback& playback, NoteEventBuffer& out);
```

1. `groove_spec_conformance_tests.cpp`, seen to fail first: for each case with an arrangement, load it
   with `loadGroovePiece()`, render from 0 to one bar past its end, and compare every note's time and
   velocity with the case's own entries, lanes, onsets and levels. Assert 23 rendered, 3 refused as
   `too-long` and 5 refused for a pulse. Do the same for the README's arrangements.
2. `piece.cpp`: `renderPiece()` as the design says, for a piece played once from its start.
3. Add `NoticesAMovedEntry`, `NoticesAMissingCutOff` and `NoticesAnAlteredAccentInAPiece`, each
   changing one thing in a loaded piece and expecting a difference.
4. Add `piece.cpp` and `piece.h` to the files the real-time safety check scans. Put a `push_back` in
   `piece.cpp`, see the check fail, and take it out.
5. Run every token. Close GV09. Commit.

## Task 2 — The song position decides, with a start and a repeat

**Files:** create `tests/piece_render_tests.cpp`; modify `engine/src/piece.cpp`,
`tests/CMakeLists.txt`.

**Consumes:** `renderPiece()` and `PiecePlayback`.

1. `piece_render_tests.cpp`, a property test over the README's piece, one with a 7/8 passage among
   4/4 ones, and one whose length is not whole bars. With fixed seeds, render blocks of random size,
   from random starts and with jumps, with repeat off and on, and expect the notes of one pass in
   even blocks: the same times, velocities and lanes, none lost and none twice.
2. Delay the change of entry to the next block's edge in `piece.cpp`, see that test fail, and undo it.
3. A start at bar 3 is silent for 8 quarter notes in 4/4 and for 7 in 7/8, and the first entry follows.
   The start does not move when the transport's time signature changes. A negative position is silent.
4. With repeat off nothing plays past the end. With it on, cycle *k* starts at exactly *k* lengths,
   the thousandth included.
5. Every note ends by the end of its entry. A piece of only silence, with the shortest entries the
   language allows and repeat on, renders at once.
6. Run every token. Close GV10, GV11 and GV12. Commit.

## Task 3 — The limits are reported to groove-spec, and the documents agree

**Files:** modify `docs/plans/groove-spec-v2/evidence/M002-S02.md`,
`openspec/changes/play-groove-spec-arrangements/design.md`, `docs/groove-spec-parameters.md`,
`ARCHITECTURE.md`, `CHANGELOG.md`.

1. File one issue in `JimAKennedy/groove-spec`: a declaration cannot state how many passages, how many
   entries or how long a piece an engine holds, with Poly's three limits; and an engine with little
   memory needs `maxWork`, with the figures measured in S01. Add anything else found on the way.
2. Link it in the evidence.
3. In the change's `design.md`, move the greatest length to the confirmed decisions, and say how the
   start is stored.
4. Describe `renderPiece()` in `ARCHITECTURE.md` and `docs/groove-spec-parameters.md`, and add M002 to
   the changelog, saying that no person can load a piece yet.
5. Run every token. Close GV13 and the slice. Commit.
