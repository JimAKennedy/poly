# M001/S01 — A spec's accent levels are heard

**Slice:** M001/S01 in `docs/plans/groove-spec-v2/ledger.md`
**Rows:** GV01, GV02, GV03
**Requirements:** `groove-spec-performance` in
`openspec/changes/play-groove-spec-arrangements/`: *Accent levels are heard*, *Declared
capabilities* (its accent levels), *Refusal instead of approximation*
**Classification:** bounded; the design was approved on 2026-12-24, in `M001-decisions.md`

## Task status

- [x] 1. The loader gives each level its strength, and Poly declares four
- [x] 2. The owner listens in Cubase

## Definition of Done

Copied verbatim from the slice:

- [x] The 19 groove-spec cases that need only more accent levels render with the right hits and
      levels, read from rendered notes, and the count of cases is asserted
- [x] Every document that loaded before renders the same notes as before, at the velocities
      the owner chose
- [x] A list of five accents is refused, naming 5 and 4
- [x] The owner has listened to two, three and four levels in Cubase and agreed the loudness

## Validation

| Token | Command |
|---|---|
| `format` | `pre-commit run --all-files` |
| `unit` | `cmake --build build --config Release --parallel && ctest --test-dir build --build-config Release --output-on-failure` |
| `engine-isolation` | `cmake -S . -B build-engine -DCMAKE_BUILD_TYPE=Release -DPOLY_ENGINE_ONLY=ON && cmake --build build-engine --parallel && ctest --test-dir build-engine --output-on-failure` |
| `webui-e2e` | `npm --prefix webui test` |
| `guards` | `bash scripts/check-guards.sh` |
| `site-unit` | `npm --prefix site test` |
| `doc-conformance` | `bash scripts/check-doc-conformance.sh` |
| `doc-discipline` | `bash scripts/check-doc-discipline.sh` |

> **After task 2:** the owner chose fixed velocities, 110, 90, 80 and 72 over plain hits at 64.
> They replace the evenly spread strengths that task 1 below describes and first shipped.

## Task 1 — The loader gives each level its strength, and Poly declares four

**Files:** modify `engine/src/groove_spec.cpp`, `tests/groove_spec_tests.cpp`,
`tests/groove_spec_conformance_tests.cpp`, `tests/fixtures/groove-spec-set.json`,
`tests/fixtures/groove-spec-set.expected.json`, `webui/poly_engine.js`,
`webui/poly_engine.wasm`, `docs/groove-spec-parameters.md`,
`site/src/content/docs/guide-using-poly.mdx`, `CHANGELOG.md`.

**Produces:** in a loaded groove, an accent of level *k* is stored as (*n* − *k* + 1) / *n*,
where *n* is the length of the longest accent list in the document. S02 shows these strengths.

1. `tests/groove_spec_tests.cpp`: expect four declared levels. Load lanes with lists of one, two,
   three and four accents, and expect velocities 108; 108, 94; 108, 99, 89; and 108, 101, 94, 87.
   Load one document whose lanes have lists of two and one, and expect level 1 to be 108 in both.
   Load a list of five, and expect one refusal holding 5 and 4.
2. `tests/groove_spec_conformance_tests.cpp`: read each hit's level from the case (`levels` where
   the case has it, else 1 for each pulse in `accented`), and *n* from the document's lists. Expect
   the velocity `lround(127 * (v + (n - k + 1) / n * 0.6 * (1 - v)))`, *v* being 80/127, and 80 for
   a plain hit. Expect a refusal for levels only where a list has more than four. Expect 84 cases
   rendered and 39 refused. Add `NoticesTwoSwappedLevels`, which swaps the strengths of two levels
   in a loaded groove and expects a difference.
3. Build and see these fail because Poly declares one level.
4. `engine/src/groove_spec.cpp`: declare `"accentLevels": 4`. After a successful `perform`, read
   the document with `groovespec::read` and take the longest `accents` among its `plays`. Pass that
   to `fillLane`, which stores the strength above. See the tests pass.
5. Shared set: rename nothing; keep "two accent levels", which now loads, and add "five accent
   levels", which is refused. Run the host test with `POLY_WRITE_SPEC_RESULTS=1`, and read the
   difference: only those two entries may change.
6. Rebuild the browser's engine with `bash scripts/build-wasm.sh`, copy its two files to `webui/`,
   and see the shared set pass in the browser.
7. Correct `docs/groove-spec-parameters.md` (the accents row and the limits table), the guide's
   list of what Poly refuses, and the changelog.
8. Run every token. Close GV01 and GV02. Commit.

## Task 2 — The owner listens in Cubase

**Files:** modify `docs/plans/groove-spec-v2/evidence/M001-S01.md`,
`docs/plans/groove-spec-v2/M001-decisions.md`, the ledger and this plan.

**Consumes:** task 1's build. **This is a planned pause.**

1. Build the plugin, and check it with `pluginval` at strictness 5.
2. Keep the installed `~/Library/Audio/Plug-Ins/VST3/poly_plugin.vst3` as a backup beside it, and
   install the new build. Cubase must be closed.
3. Put three documents in `~/Downloads`, with two, three and four levels on one lane over a plain
   kick, and check that each loads through the engine with the velocities of task 1.
4. Ask the owner how they sound. If the numbers change, change them in task 1's tests first, then
   the loader, and run every token again.
5. Record what was heard and agreed. Close GV03 and the slice. Commit.
