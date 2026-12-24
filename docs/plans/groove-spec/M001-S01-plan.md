# M001/S01 — Complement lanes follow what the source plays

**Slice:** M001/S01 in `docs/plans/groove-spec/ledger.md`
**Rows:** PS01, PS02
**Requirements:** `complement-lanes` in `openspec/changes/play-groove-specs/`: *Complement
follows the source's played pattern*; *Agreeing sources are unchanged*
**Classification:** bounded

## Task status

- [x] 1. A complement is taken from the pattern its source plays
- [ ] 2. The presets are held to sources that agree, and shown unchanged

## Definition of Done

Copied verbatim from the slice:

- [ ] The complement of the 40-pulse *Psappha* sieve and of a 16-step son clave, each
      played as a fixed pattern, is wrong on no step, by a test seen red on the old code
- [ ] Every factory preset renders the same events as before the change, at its shipped
      macros and at both ends of density and complexity
- [ ] `docs/engine-spec.md` says which pattern a complement is taken from, and the
      changelog says which saved projects change

## Validation

| Token | Command |
|---|---|
| `format` | `pre-commit run --all-files` |
| `unit` | `cmake --build build --config Release --parallel && ctest --test-dir build --build-config Release --output-on-failure` |
| `engine-isolation` | `cmake -S . -B build-engine -DCMAKE_BUILD_TYPE=Release -DPOLY_ENGINE_ONLY=ON && cmake --build build-engine --parallel && ctest --test-dir build-engine --output-on-failure` |
| `rt-safety` | `bash scripts/check-realtime-safety.sh` |
| `site-unit` | `npm --prefix site test` |
| `doc-conformance` | `bash scripts/check-doc-conformance.sh` |
| `doc-discipline` | `bash scripts/check-doc-discipline.sh` |

## Task 1 — A complement is taken from the pattern its source plays

**Files:** modify `tests/kotekan_mode_tests.cpp`, `engine/src/engine.cpp`,
`tests/preset_conformance_tests.cpp`, `engine/src/presets.cpp` (comments only),
`docs/engine-spec.md`, `CHANGELOG.md`.

1. In `tests/kotekan_mode_tests.cpp` add a helper `makeFixedPair(onsets, length, cycleSteps,
   mode)`: lane 0 is a timeline lane with that `fixedPattern`, `fixedPatternLength = length`
   and `cycle.steps = cycleSteps` at subdivision 16; lane 1 has `cycle.steps = length`,
   `kotekanSourceLane = 0` and the mode. Add a render helper covering `length / 4.0` quarter
   notes.
2. Add tests:
   - `FixedSourceSieveIsComplementedExactly`: the 40-pulse sieve 0 1 3 4 6 8 10 11 12 13 14
     16 17 19 20 22 23 25 27 28 29 31 33 35 36 37 38. Every step is in exactly one lane.
   - `FixedSourceClaveIsComplementedExactly`: 0 3 6 10 12 of 16.
   - `FixedLengthGovernsWhenItDiffersFromCycleSteps`: the clave with `cycleSteps` 4.
   - `ZeroFixedLengthFallsBackToCycleSteps`: the clave with `fixedPatternLength` 0 and
     `cycle.steps` 16.
   - `CellModesReadTheFixedPattern`: Telu and Empat over the clave leave no step unstruck,
     and strike step `s` wherever the clave is silent at `s % 3` or `s % 4`.
3. Run `ctest --test-dir build -R KotekanMode`. The new tests must fail on wrong steps.
4. In `buildLanePattern`, take the source's played length (`fixedPatternLength` when it is
   above 0 in timeline mode, else `cycle.steps`) and its played pattern (`fixedPattern` in
   timeline mode, else `euclidean`). Use that length in the three loops that read
   `src.cycle.steps`. Allocate nothing.
5. Make `deriveKotekanPattern` in `tests/preset_conformance_tests.cpp` read the source the
   same way, since its comment promises the engine's exact derivation. Correct the comment on
   `lockReferentLane`, which says the complement ignores `fixedPattern`.
6. In `docs/engine-spec.md`, say beside the mode table which pattern `src` is. In
   `CHANGELOG.md` under *Fixed*, say that a saved project changes where the source lane's
   fixed pattern no longer matches its Euclidean settings.
7. Run every token. Commit. Closes PS01.

## Task 2 — The presets are held to sources that agree, and shown unchanged

**Files:** modify `tests/kotekan_mode_tests.cpp`.

1. Add `EveryPresetSourceAgreesWithItsEuclideanSettings`: for each factory preset and each
   complement lane whose source is a timeline lane, the source's `fixedPattern` over its
   length equals `euclidean(hitCount, cycle.steps, rotation)`. Count the lanes checked and
   require more than 0. See it red by flipping one step of a source inside the test, then
   remove the flip.
2. Outside the tree, render every preset for 128 quarter notes with the engine from
   `origin/main` and with this branch's, at the shipped macros and with density and then
   complexity at 0 and at 1. Compare lane, position, pitch and velocity of every event.
   Record the event count and the number that differ.
3. Run every token. Tick the definition of done, set the slice `done`, commit. Closes PS02.
