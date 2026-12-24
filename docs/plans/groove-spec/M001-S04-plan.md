# M001/S04 — The rendered output is proven

**Slice:** M001/S04 in `docs/plans/groove-spec/ledger.md`
**Rows:** PS15, PS16
**Requirements:** `groove-spec-performance` in `openspec/changes/play-groove-specs/`:
*Exact performance*
**Classification:** bounded

## Task status

- [x] 1. Every performing case is rendered and compared
- [ ] 2. CI proves it, and groove-spec hears what was learned

## Definition of Done

Copied verbatim from the slice:

- [ ] Every groove-spec case that expects a performance either renders with the case's
      hits and accents or is refused for a pulse Poly does not declare; the test counts
      both, 33 and 4 at `v1.0.0`, so a case cannot be skipped unseen
- [ ] The test reads rendered notes, and fails when one hit, one accent or one lane's
      pulse is altered
- [ ] groove-spec has an issue for anything awkward found, or the evidence says there
      was nothing

## Validation

| Token | Command |
|---|---|
| `format` | `pre-commit run --all-files` |
| `unit` | `cmake --build build --config Release --parallel && ctest --test-dir build --build-config Release --output-on-failure` |
| `engine-isolation` | `cmake -S . -B build-engine -DCMAKE_BUILD_TYPE=Release -DPOLY_ENGINE_ONLY=ON && cmake --build build-engine --parallel && ctest --test-dir build-engine --output-on-failure` |
| `doc-discipline` | `bash scripts/check-doc-discipline.sh` |

## Task 1 — Every performing case is rendered and compared

**Files:** create `tests/groove_spec_conformance_tests.cpp`; modify `tests/CMakeLists.txt`.

1. Make `nlohmann_json` available to `poly_tests` in engine-only builds too, by moving its
   declaration above the `if(NOT POLY_ENGINE_ONLY)` block. Define `GROOVE_SPEC_CASES` as
   groove-spec's fetched `conformance` directory.
2. For each `*.json` there whose `expect` has `lanes`, take the document's text (`document`
   printed with its keys in written order, or `documentText`) and call `loadGrooveSpec`.
   - Refused: every refusal is a missing pulse, and at least one lane's expected pulse is
     outside 1/1, 1/2, 1/4, 1/8 and 1/16. Count it.
   - Loaded: render in blocks of half a quarter note over three of each lane's expected
     periods. A pulse `p/q` is `4p/q` quarter notes. The lane's onsets must be exactly the
     expected ones repeated, within 1e-9, and the louder notes exactly the accented ones.
     Lanes are matched by name. Count it.
3. Require 33 rendered and 4 refused, and *Psappha* among the rendered by name.
4. See it red three times, altering what the test compares against or what is loaded, and
   record each message: drop one hit, drop one accent, double one lane's `subdivision`.
5. Run every token. Commit. PS15 stays open until task 2.

## Task 2 — CI proves it, and groove-spec hears what was learned

**Files:** the evidence file, the ledger, this plan.

1. Push. Wait for CI, and record the run and the test jobs on macOS, Linux and Windows.
2. List anything in version 1 that was awkward to perform. Open a groove-spec issue for each,
   or record that there was nothing. Say whether version 1 needs changing before groove-spec's
   next milestone. Lifting the hold there is the owner's act, in that repository.
3. Tick the definition of done, set PS15, PS16 and the slice `done`, run `format` and
   `doc-discipline`, commit.
