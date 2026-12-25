# M003/S04 — Cubase keeps it, and the guide explains it

**Slice:** M003/S04 in `docs/plans/groove-spec-v2/ledger.md`
**Rows:** GV28, GV29, GV30
**Requirements:** `openspec/changes/play-groove-spec-arrangements/`, `groove-spec-arrangements`: *A
piece is saved with the project*, *A piece can be followed*, *A chosen start*
**Classification:** bounded; [the design](M003-S03-S04-design.md) was approved on 2026-12-24

## Task status

- [x] 1. The example, and the Cubase test ready to run
- [x] 2. The guide, the README and the changelog
- [ ] 3. Two runs in Cubase, and what the language needs

## Definition of Done

Copied verbatim from the slice:

- [ ] A piece loaded in Cubase plays the same after save and reopen, and from the middle, shown by
      a named nightly run
- [ ] The guide says how to load and follow a piece, what Poly's limits are, and how it differs from
      the scene chain
- [ ] The changelog and README say that Poly plays pieces
- [ ] The evidence says whether version 2 of the language needs changing

## Validation

| Token | Command |
|---|---|
| `format` | `pre-commit run --all-files` |
| `unit` | `cmake --build build --config Release --parallel && ctest --test-dir build --build-config Release --output-on-failure` |
| `cubase-harness` | the command `.jk/validations.yml` gives it |
| `site-unit` | the command `.jk/validations.yml` gives it |
| `doc-conformance` | `bash scripts/check-doc-conformance.sh` |
| `doc-discipline` | `bash scripts/check-doc-discipline.sh` |

Every task also runs `jk-standards ledger`, appends to `evidence/M003-S04.md`, and commits by path
with the trailers `Plan:`, `Slice:` and `Rows:`.

## The example

`site/public/examples/groove-spec-piece.json`: `verse` for 2 bars of 4/4, `turn` for 4 bars of 7/8,
`verse` for 2 bars. The guide shows and offers it, the shared set holds it for both hosts, and Cubase
loads it. In Cubase it starts at bar 5, so its entries begin at quarter notes 16, 24 and 38, and it ends
at 50. The fixture's right locator is at bar 9, quarter note 32: eight into `turn`, and inside a bar of 7/8.
(Corrected after the first run in Cubase. The plan had the locator at bar 5 and the piece at bar 2.)

## Task 1 — The example, and the Cubase test ready to run

Files: the example; `tests/fixtures/groove-spec-set.json` and its expected file;
`tests/cubase/midi-remote/JkDigital_PolyTest.js` and `README.md`; `tests/cubase/driver/play_scenario.py`
and `README.md`; `tests/cubase/e2e/piece.spec.ts`; `tests/cubase/e2e/lib/piece-contract.ts` and
`.test.ts`; `tests/cubase/e2e/lib/cdp.ts`; `.github/workflows/cubase-nightly.yml`.

- The remote gains CC 29, the command *To Right Locator*. The driver gains `--then-from-right BARS`:
  after the passage it jumps there with the transport rolling, and plays that many bars more.
- `polyEditors()` knows an editor that shows a piece, which has no lanes in sight.
- `piece.spec.ts` has two passes, as `groove-spec.spec.ts` has. *save* loads the example, sets the start
  to bar 5 and Repeat on, records the state and saves. *reopen* compares the state, plays 14 bars, jumps
  to the right locator, and plays 2 bars more.
- `piece-contract.ts` writes out every hit and velocity by hand from the document, never from Poly. It
  fails unless the second pass begins inside the second entry. `gv28-move-hit` expects one hit of the
  second entry a pulse late.

1. The contract's unit tests, seen to fail; the driver's. 2. Implement. 3. `cubase-harness`, `unit`,
`webui-e2e` for the shared set, `guards`, `actionlint`. Commit.

## Task 2 — The guide, the README and the changelog

Files: `site/src/content/docs/guide-using-poly.mdx`, `site/tests/groove-spec-guide.test.mjs`,
`README.md`, `CHANGELOG.md`, `docs/cubase-workflow.md`, `docs/ui-guide.md` if they disagree. Closes GV29.

1. Tests, seen to fail: the guide has a section on pieces after the one on groove specs; it shows and
   offers the example, which is the shared set's document; its limits are `piece.h`'s; it links to the
   scene chain and says how they differ; it no longer says that Poly refuses an arrangement.
2. Write it. 3. `site-unit`, `doc-conformance`, `doc-discipline`. Look at the page. Commit.

## Task 3 — Two runs in Cubase, and what the language needs

The owner has allowed the push of this branch and both runs. The second is meant to fail, and posts on
the public "Cubase nightly failure" issue.

1. Push the branch. Run the nightly on it with no perturbation; it must be green, and the capture is read.
2. Run it with `gv28-move-hit`; only the reopen step of this test may fail, on the moved hit. Say on the
   issue that the failure was deliberate.
3. Record both by run number. Write whether version 2 of the language needs changing. Close GV28, GV30,
   the definition of done and the slice.
