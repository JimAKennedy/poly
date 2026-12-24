# M003/S02 — Cubase keeps it, and the guide explains it

**Slice:** M003/S02 in `docs/plans/groove-spec/ledger.md`
**Rows:** PS25, PS26
**Requirements:** `groove-spec-loading` in `openspec/changes/play-groove-specs/`: *A loaded groove
is saved with the project*
**Classification:** architectural; the approved design is `M003-S02-design.md`

## Task status

- [x] 1. A loaded groove survives a save, by a host test
- [ ] 2. The Cubase test, ready to run
- [ ] 3. The guide, the README and the changelog
- [ ] 4. Two runs in Cubase

## Definition of Done

Copied verbatim from the slice:

- [ ] A spec loaded in Cubase plays the same hits and accents after save and reopen, shown
      by a named nightly run
- [ ] The guide says how to load a spec, what Poly refuses, and where the language is
      described
- [ ] The changelog and README say Poly plays groove specs

## Validation

| Token | Command |
|---|---|
| `format` | `pre-commit run --all-files` |
| `unit` | `cmake --build build --config Release --parallel && ctest --test-dir build --build-config Release --output-on-failure` |
| `cubase-harness` | `npm --prefix tests/cubase/e2e run typecheck && npm --prefix tests/cubase/e2e run test:unit && python3 -m unittest discover -s tests/cubase -p 'test_*.py'` |
| `site-unit` | as `.jk/validations.yml` declares it |
| `doc-conformance` | `bash scripts/check-doc-conformance.sh` |
| `doc-discipline` | `bash scripts/check-doc-discipline.sh` |

## Names used throughout

- `site/public/examples/groove-spec.json`: groove-spec's README groove. The guide shows it and
  offers it for download, the host test loads it, and the Cubase test loads it
- `tests/cubase/e2e/groove-spec.spec.ts` and `tests/cubase/e2e/lib/groove-contract.ts`
- Session `groove`, modes `save` and `reopen`
- `POLY_E2E_MUTATE=ps25-move-hit`, which moves one expected hit by a pulse

## Task 1 — A loaded groove survives a save, by a host test

**Files:** create `site/public/examples/groove-spec.json`; modify
`tests/host/groove_spec_host_tests.cpp`.

1. Host test: load the example and *Psappha*, save, restore into a fresh plugin, and compare every
   field of the state the page is sent, the lane names, the label and the notes of four bars. The
   example file equals the shared set's `readme` document. A field that is not saved is a halt.
2. The code should already pass, so see each comparison fail by breaking what it covers.
3. Run the tokens. Commit.

## Task 2 — The Cubase test, ready to run

**Files:** create the two Cubase files above and `lib/groove-contract.test.ts`; modify
`.github/workflows/cubase-nightly.yml`.

1. Unit tests for the contract, without Cubase: the README's four bars pass; a missing hit, an
   extra hit, a moved hit, a wrong accent, an empty capture and a capture shorter than four bars
   each fail; a changed state field is named; the perturbation makes good notes fail. See them fail.
2. Write the contract. The hits and accents it expects are written out from groove-spec's README,
   not read from Poly.
3. Write the spec. Save: give the page's own file input the example, wait for the panel, record the
   state, save, and confirm by the file's time. Reopen: compare the state, play four bars, compare
   the notes.
4. Add the two workflow steps beside the save-and-reopen ones, and the perturbation's name to the
   input's description. Run the tokens. Commit.

## Task 3 — The guide, the README and the changelog

**Files:** modify `site/src/content/docs/guide-using-poly.mdx`, `README.md`, `CHANGELOG.md`; create
`site/tests/groove-spec-guide.test.mjs`.

1. Site test: the guide has the section, shows and links the example file, links groove-spec and the
   parameter reference, and the example equals the shared set's `readme`. See it fail.
2. Write the section after *Scene Chaining*: loading in the plugin and in the browser, `Go back`,
   what Poly refuses. Check each claim against the code. Add `Load` to the header's description.
3. README: a line in the feature list. Changelog: M001's and M002's entries stop saying the plugin
   cannot load a spec. The entry for M003 is `/jk:ship`'s.
4. Build the site and look at the page. Run the tokens. Close PS26. Commit.

## Task 4 — Two runs in Cubase

**Files:** `docs/plans/groove-spec/evidence/M003-S02.md`.

1. Push the branch. Start *Cubase Nightly (L4)* on it with no perturbation. Every step must pass.
2. Start it again with `ps25-move-hit`. The reopen step must fail on the moved hit, and nothing
   else may fail.
3. Say on the "Cubase nightly failure" issue that the failure was deliberate, and close it if this
   run opened it.
4. Record both runs. Close PS25 and the slice. Commit.
