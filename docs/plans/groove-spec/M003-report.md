# M003 — The plugin loads a spec

**Review-gate report.** Generated from the ledger, `git log`, the evidence files and
`M003-decisions.md`. `/jk:ship` is the next step, and it is the owner's to take.

**Vision:** A person with a spec file loads it in their DAW as they would in the browser,
and finds it in the project when they come back.

**Branch:** `milestone/M003-plugin-loads-specs`, pushed for the Cubase runs; no pull request ·
**Ledger:** `docs/plans/groove-spec/ledger.md`

## The result

`Load` and dropping a file now work in the plugin's own window as they do in the browser, with the
same panel, reasons and `Go back`. In Cubase 14 on Windows, groove-spec's README groove was loaded
through the editor, saved and reopened. It then played the 72 hits of four bars with every accent
right ([run 51617120282](https://github.com/JimAKennedy/poly/actions/runs/51617120282)). The same test
with one expected hit moved failed on that hit alone
([run 51619571868](https://github.com/JimAKennedy/poly/actions/runs/51619571868)).

The guide has a new section, *Playing a Groove Spec*, with that groove to download.

Two faults were fixed on the way: a long name that stopped the browser's engine for good, and
presets that could lose lane changes in the plugin.

## Slices

| Slice | Title | Rows | Status |
|---|---|---|---|
| M003/S03 | Poly reads version 2 of the language | PS27 | done |
| M003/S01 | The plugin loads the same file with the same result | PS24, PS28 | done |
| M003/S02 | Cubase keeps it, and the guide explains it | PS25, PS26 | done |

## Look at these twice

1. **Nobody has tried this by hand, and nothing automatic runs the editor on macOS.** The Cubase
   test is on Windows and uses the file input directly. The operating system's file chooser, and
   dropping a file on the plugin's window, are untested in a DAW on either system. Try both on the
   Mac before shipping.
2. **How the audio thread takes a groove has changed.** A preset or a spec now arrives as one whole
   scene. It wins over single-lane edits sent before it. Two guards against messages arriving
   nanoseconds apart are in the code, but no test fails without them.
3. **Choosing Init in the plugin now resets the macros too.** The UI guide already said it did.
4. **The engine the page downloads grows again**, from 439 KB to 501 KB before compression, for
   groove-spec `v2.1.0`. `wasm-freshness` will fail until this deploys, as it did for M002.
5. **Accent levels and arrangements, new in version 2 of the language, are refused by name.** Each
   needs a design of its own.
6. **One browser test timed out once and was not explained.** In S03, `a file can be chosen by
   keyboard, twice in a row` waited 30 seconds with seven other checks running. It then passed 160
   repeats out of 160 and every full run since.
7. **The Cubase nightly gains two sessions.** The normal run took about 14 minutes against about 12
   before; its limit is 45.
8. **Linux has not run this yet.** Windows has: all 803 C++ tests passed there.

## Found and left alone

- **The guide's ordinary code blocks are hard to read in the light theme**: light-theme colours on a
  dark background. The new example avoids this. The build commands in *Using Poly* still have it.
- **The screenshot in the README and the guide has no `Load` button.** It is older than M002.
- **`docs/testing-strategy.md` says the Cubase workflow is started by hand on `main` only.** The two
  runs here were on this branch, as approved. The workflow itself does not enforce that rule.
- **The chain mode parameter's registered default differs from the value an opened project shows.**
  It is not part of a groove.
- **Edits while a scene chain plays may reach the wrong scene in the preview.** Seen by reading the
  code, as M002's report said, and still not tested.
- Still open from before: #426, timeline weighting, and #427, the preview's drawing.

## Definition of done

**M003/S03**

- [x] The library is pinned at the commit `v2.1.0` names
- [x] In the browser, a small file with a very long name is refused with its place, and the
      engine still plays
- [x] Every groove-spec case that performs either plays exactly in Poly, or is refused for a
      pulse, a number of accent levels or an arrangement that Poly does not declare

**M003/S01**

- [x] The plugin loads a spec, shows refusals and goes back through the same interface as
      the preview
- [x] For every document in a shared set, the preview and the plugin hold the same groove
      or show the same reasons
- [x] After a load, the audio thread plays the new groove without a block that mixes old
      and new lanes
- [x] Choosing any factory preset in the plugin gives the audio thread every lane of it

**M003/S02**

- [x] A spec loaded in Cubase plays the same hits and accents after save and reopen, shown
      by a named nightly run
- [x] The guide says how to load a spec, what Poly refuses, and where the language is
      described
- [x] The changelog and README say Poly plays groove specs

## Validation

| Slice | Tokens | Result |
|---|---|---|
| S03 | `format`, `unit`, `webui-e2e`, `e2e`, `guards`, `doc-discipline` | all exit 0 |
| S01 | `format`, `unit`, `rt-safety`, `webui-e2e`, `guards`, `doc-discipline` | all exit 0 |
| S02 | `format`, `unit`, `cubase-harness`, `site-unit`, `doc-conformance`, `doc-discipline` | all exit 0; two runs in Cubase |

On the last code and guide commits: 803 tests in the full build, 649 in the build without the VST3
SDK, 444 browser tests, 448 site unit tests and 77 of the Cubase harness's own passed. On the
finished branch the whole pre-push gate passed, with pluginval at strictness 5, and so did `e2e`,
which rebuilt the committed `poly_engine.wasm` byte for byte.

## Traceability

- docs(plans): plan groove-spec M003, and take groove-spec v2.1.0 first — M003/S03 (PS24, PS27, PS28)
- fix(engine): take groove-spec v2.1.0, so a long name cannot stop the browser — M003/S03 (PS27)
- feat(plugin): the audio thread takes a whole scene in one message — M003/S01 (PS24)
- fix(plugin): choosing a preset gives the audio thread every lane of it — M003/S01 (PS28)
- feat(plugin): the controller loads a groove spec and goes back — M003/S01 (PS24)
- feat(plugin): load a groove spec from the plugin's own window — M003/S01 (PS24)
- docs(plans): plan groove-spec M003/S02 — M003/S02 (PS25, PS26)
- test(plugin): a loaded groove spec is saved with the project — M003/S02 (PS25)
- test(cubase): a groove spec loaded in Cubase is saved and plays the same — M003/S02 (PS25)
- docs(guide): how to play a groove spec in Poly — M003/S02 (PS26)
- docs(plans): a groove spec survives a Cubase project, shown by two runs — M003/S02 (PS25)

Commits with no slice: none. This report's own commit is not listed.

## Decisions

Copied from `M003-decisions.md`.

Append-only. Every question asked while planning and executing M003, its answer, and
every choice made on the owner's behalf.

### 2026-12-24 — planning M003

- **Q:** groove-spec `v2.1.0` is tagged. Should Poly take it now or later? — **A:** Now, as a
  slice of M003 done before the other two. It fixes a crash: in the browser, a file of 32 KB with
  a pattern name of 16,000 characters stops the engine for good. `v2.1.0` limits a name to 128
  characters.
- **Decision:** accent levels and arrangements stay out of M003, and Poly refuses them by name —
  **Why:** the first needs a loudness for each level and the second needs passages played in
  sequence. Each needs its own design, and nothing in M003 depends on them.
- **Decision:** the new slice is `M003/S03`, although it comes first — **Why:** the other two were
  already numbered, and the designs name them.
- **Q:** Do you approve the two M003 designs? — **A:** Approved both, `M003-S01-design.md` and
  `M003-S02-design.md`.
- **Q:** Choosing a preset in the plugin can lose lane changes that arrive between two audio
  blocks. In a test of the processor 16 of 56 presets ended up wrong. Fix it here, or file an
  issue? — **A:** Fix it here, in M003/S01, under a row of its own.
- **Q:** May this branch be pushed to GitHub, and the Cubase nightly started on it twice on the
  Windows machine, once normally and once with a perturbation that must fail? — **A:** Yes. The
  failing run will post on the "Cubase nightly failure" issue.
- **Decision:** M003/S02 is planned when M003/S01 is done — **Why:** its Cubase test uses names
  that slice creates. Its design is approved, so no question waits there.

### 2026-12-24 — executing M003/S01

- **Judgment call:** a scene and a project also win over single-lane edits sent before them that are
  still waiting — **Why:** otherwise a step clicked just before a load lands in the loaded groove,
  which is the mixing the definition of done forbids.
- **Judgment call:** Init now resets the macros in the plugin — **Why:** it follows from sending the
  whole scene, and the UI guide already says that Init resets all parameters.

### 2026-12-24 — planning M003/S02

- **Decision:** the example is one file that the guide shows and offers for download, at
  `site/public/examples/groove-spec.json` — **Why:** a reader can then load the very file they are
  reading about, and one file cannot drift from itself.
- **Decision:** the two Cubase runs come last — **Why:** they then cover the finished branch.
