---
class: gated
---

# Groove spec — delivery ledger

**Source:** openspec/changes/archive/2026-12-24-play-groove-specs/
**Slug:** groove-spec

Poly plays a [groove spec](https://github.com/JimAKennedy/groove-spec) exactly, or says
what it cannot play. The change named above says what Poly must do; this ledger says how
it is delivered and proven. The case for it, and the measurements behind it, are in
[the vision](vision.md).

## Reconciliation, before any structure

The vision was checked against Poly's `main` at `90c6b19` and groove-spec on 2026-12-23,
before any structure was agreed.

| | |
|---|---|
| Already satisfied | 0. Nothing in Poly reads a spec |
| Fixed in groove-spec first | Seven problems an engine would have met, among them a result without pulses or lane order, a capability check that refused playable rhythms, and an 86 KB file that took over 50 seconds. All are in `v1.0.0`, and each was re-tested from Poly's side |
| Corrected in the vision | The case counts, the period trap, the pin, and the complement defect, which the vision had put out of scope |
| Outstanding | Every row below |

**Taken on 2026-12-23 by the owner:** all three milestones run before open-source-launch
M011 resumes; the complement defect is fixed in M001; and M001 has the four slices below.
The six proposals listed in the change's `design.md` are confirmed when the milestone that
needs them is planned.

## Milestone M001 — The engine plays a spec

**Vision:** A groove spec given to Poly's engine comes out as exactly its hits and
accents, or as the reasons it cannot be played.

**Branch:** milestone/M001-engine-plays-specs
**Status:** done
**Demo:** A test loads groove-spec's own *Psappha* case and finds its published onsets in
the notes Poly renders.

### Slice M001/S01 — Complement lanes follow what the source plays

**Plan:** M001-S01-plan.md
**Validation:** format, unit, engine-isolation, rt-safety, site-unit, doc-conformance, doc-discipline
**Evidence:** evidence/M001-S01.md
**Status:** done

**Definition of Done**

- [x] The complement of the 40-pulse *Psappha* sieve and of a 16-step son clave, each
      played as a fixed pattern, is wrong on no step, by a test seen red on the old code
- [x] Every factory preset renders the same events as before the change, at its shipped
      macros and at both ends of density and complexity
- [x] `docs/engine-spec.md` says which pattern a complement is taken from, and the
      changelog says which saved projects change

| ID | Item | Source | Kind | Lands in | Verification | Status |
|---|---|---|---|---|---|---|
| PS01 | `buildLanePattern` derives a complement from the source's Euclidean settings and ignores its `fixedPattern`. Measured: wrong on 25 of 40 steps for the *Psappha* sieve and 5 of 16 for a son clave | complement-lanes: Complement follows the source's played pattern | `defect` | `engine/src/engine.cpp`, `tests/kotekan_mode_tests.cpp`, `docs/engine-spec.md`, `CHANGELOG.md` | The new tests fail before the fix and pass after, in all three complement modes and with a fixed length that differs from `cycle.steps` | `done` |
| PS02 | All four complement lanes in the factory presets have a fixed-pattern source. A trial fix changed no event, and nothing in the suite would notice if the real one did | complement-lanes: Agreeing sources are unchanged | `coverage` | `tests/kotekan_mode_tests.cpp` | A test requires each such source's fixed pattern to equal its Euclidean pattern, seen red on an altered source; the evidence records a before-and-after comparison of every preset | `done` |

### Slice M001/S02 — Poly links groove-spec and states what it can play

**Plan:** M001-S02-plan.md
**Validation:** format, unit, engine-isolation, guards, doc-discipline
**Evidence:** evidence/M001-S02.md
**Status:** done

**Definition of Done**

- [x] Poly's engine builds with groove-spec on macOS, Linux and Windows and for
      WebAssembly, pinned by full commit SHA, in CI
- [x] Poly's capability declaration is one definition in code, and a test fails if it
      disagrees with the engine's limits or the plugin's subdivision values
- [x] The table of which Poly parameter performs which concept is in Poly's docs
- [x] The packages Poly ships carry groove-spec's licence

| ID | Item | Source | Kind | Lands in | Verification | Status |
|---|---|---|---|---|---|---|
| PS03 | Poly does not link groove-spec. Pin commit `3ed9872b5f49bbe7db969b08963bf6f922fa4f2a`, which `v1.0.0` names, and not the tag object's own SHA | Proposal: What Changes | `tooling` | `CMakeLists.txt`, `engine/CMakeLists.txt` | Every CI build job passes, the WebAssembly one included, and `engine-isolation` passes with no VST3 SDK | `done` |
| PS04 | Poly has no declaration of what it performs | groove-spec-performance: Declared capabilities | `capability` | `engine/include/poly/`, `engine/src/` | A test compares the declaration with `kMaxLanes`, `kMaxSteps` and the values the subdivision parameter keeps unchanged | `done` |
| PS05 | groove-spec removed its Poly parameter table and left it to Poly: §8 of its language design at commit `dec44962b38c7c42a67920f4418b22356ebbecd1` | Vision: PS1 | `docs` | `docs/groove-spec-parameters.md`, `.github/docs-drift-map.yml` | `doc-discipline` passes with the new page mapped; its complement warning reflects PS01 | `done` |
| PS06 | groove-spec is Apache-2.0, and nothing Poly ships carries a third-party notice for it | Proposal: Impact | `packaging` | `CMakeLists.txt`, `scripts/packaging/` | The built packages contain groove-spec's licence text | `done` |

### Slice M001/S03 — A spec becomes a groove, or a list of refusals

**Depends:** M001/S02
**Plan:** M001-S03-plan.md
**Validation:** format, unit, engine-isolation, rt-safety, doc-discipline
**Evidence:** evidence/M001-S03.md
**Status:** done

**Definition of Done**

- [x] One function takes a document and returns a complete groove with lane names and
      notices, or every refusal
- [x] A groove loaded over a busy one equals the same groove loaded over an empty one
- [x] A refused document returns no groove
- [x] Nothing on the audio thread can reach the loader

| ID | Item | Source | Kind | Lands in | Verification | Status |
|---|---|---|---|---|---|---|
| PS07 | Nothing turns a performance into a `GrooveState` or passes refusals on | groove-spec-performance: Refusal instead of approximation | `capability` | `engine/include/poly/`, `engine/src/`, `tests/` | Tests load a 1/12 lane and a 77-pulse lane, and read the lane, the need and the limit in the reasons | `done` |
| PS08 | A period may be written longer than its rhythm: hits at 0 and 40 of 80 pass the check and arrive with a period of 80 | groove-spec-performance: Periods are reduced before a lane is filled | `capability` | the loader | A test loads that lane and finds a 40-step pattern | `done` |
| PS09 | A new lane is not neutral: `emphasisProb` is 0.5 and `velocitySpread` is 0.05, and global envelopes act on timeline lanes | groove-spec-performance: Nothing else changes a hit | `capability` | the loader, `tests/` | Unaccented hits all render at one velocity and accented hits at one higher velocity, over many cycles and several seeds, macros raised | `done` |
| PS10 | A spec names lanes and says nothing about notes | groove-spec-performance: Lane sounds | `capability` | the loader, `docs/midi-note-mapping.md` | A test loads eight lanes, known and unknown, and finds the documented notes with none repeated | `done` |
| PS11 | The plugin refuses names over 15 characters, and the language has no limit | groove-spec-performance: Long lane names | `capability` | the loader | A test loads a 20-character name and finds the shortened name and a notice | `done` |
| PS12 | A spec with no lanes is legal, and the plugin's lane count starts at 1 | groove-spec-performance: A spec with no lanes | `capability` | the loader | A test loads groove-spec's `readme-1` document and renders no events | `done` |
| PS13 | `period-too-long` and `too-much-work` come from the library's limits, not Poly's declaration | groove-spec-performance: Untrusted documents are bounded | `capability` | the loader | Tests load a document that meets each limit and find that refusal. The WebAssembly half is PS17 | `done` |
| PS14 | The loader allocates, and the real-time safety check does not know it exists | groove-spec-performance: Loading stays off the audio thread | `tooling` | `scripts/check-realtime-safety.sh` | The check is seen red with a loader call planted in the render path, and passes on the tree | `done` |

### Slice M001/S04 — The rendered output is proven

**Depends:** M001/S01, M001/S03
**Plan:** M001-S04-plan.md
**Validation:** format, unit, engine-isolation, doc-discipline
**Evidence:** evidence/M001-S04.md
**Status:** done

**Definition of Done**

- [x] Every groove-spec case that expects a performance either renders with the case's
      hits and accents or is refused for a pulse Poly does not declare; the test counts
      both, 33 and 4 at `v1.0.0`, so a case cannot be skipped unseen
- [x] The test reads rendered notes, and fails when one hit, one accent or one lane's
      pulse is altered
- [x] groove-spec has an issue for anything awkward found, or the evidence says there
      was nothing

| ID | Item | Source | Kind | Lands in | Verification | Status |
|---|---|---|---|---|---|---|
| PS15 | Nothing proves that what Poly plays is what the spec says. The cases come from the pinned groove-spec source, not from a copy | groove-spec-performance: Exact performance | `coverage` | `tests/` | The conformance test passes on macOS, Linux and Windows in CI, and each of the three alterations above is recorded red in the evidence | `done` |
| PS16 | groove-spec's next milestone waits for this one, and nothing here would tell it | Vision: Sequencing | `docs` | `evidence/M001-S04.md`, groove-spec's ledger | The evidence says whether version 1 needs changing. The owner lifts the hold in groove-spec's own repository | `done` |

## Milestone M002 — The web preview loads a spec

**Vision:** A person with a spec file hears it in the browser, reads why if it is refused,
and can put back what they had.

**Branch:** milestone/M002-preview-loads-specs
**Status:** done
**Demo:** Drop the groove from groove-spec's README and hear it; drop the 77-pulse sieve
and read why not.

### Slice M002/S01 — The WebAssembly engine loads a spec and can go back

**Depends:** M001/S04
**Plan:** M002-S01-plan.md
**Validation:** format, unit, engine-isolation, webui-e2e, doc-discipline, wasm-freshness
**Evidence:** evidence/M002-S01.md
**Status:** done

**Definition of Done**

- [x] The WebAssembly engine loads a document from bytes, returning the groove's lane
      names and notices or every refusal
- [x] A refused document changes nothing, and going back restores the previous groove
      exactly
- [x] The other scene and the scene chain are unchanged by a load
- [x] A document at the work limit does not stop the engine from rendering afterwards
- [x] The committed WebAssembly engine contains the loader

| ID | Item | Source | Kind | Lands in | Verification | Status |
|---|---|---|---|---|---|---|
| PS17 | The WebAssembly engine exports no way to load a spec, and has 16 MB of memory that cannot grow | groove-spec-performance: Untrusted documents are bounded | `capability` | `engine/src/groove_spec.cpp`, `engine/src/wasm_api.cpp`, `CMakeLists.txt`, `webui/poly_engine.js`, `webui/poly_engine.wasm` | A browser test loads a document at the work limit, then renders a preset; the evidence records the peak memory | `done` |
| PS18 | Nothing holds a whole groove to go back to; the only revert is per lane | groove-spec-loading: One step back | `capability` | `engine/src/wasm_api.cpp`, `webui/wasm-host.js`, `tests/`, `webui/tests/` | A test loads over an edited groove, goes back, and compares every field and lane name | `done` |
| PS19 | A load could reach beyond the active scene | groove-spec-loading: Loading replaces the active scene only | `coverage` | `tests/` | A test loads into each scene in turn and finds the other scene and the chain unchanged | `done` |
| PS20 | A half-applied load would break the promise that a refusal changes nothing | groove-spec-loading: A refused file changes nothing | `coverage` | `tests/`, `webui/tests/` | A test refuses one document of each refusal kind, and state and rendered notes are identical before and after | `done` |

### Slice M002/S02 — A person loads a file and reads what happened

**Depends:** M002/S01
**Plan:** M002-S02-plan.md
**Validation:** format, webui-e2e, site-unit, e2e, guards, doc-discipline
**Evidence:** evidence/M002-S02.md
**Status:** done

**Definition of Done**

- [x] A person can drop a spec file on the preview, or choose one, and hear it
- [x] Every refusal is shown in words with its lane or its place in the file
- [x] Going back is offered after a load, and works by keyboard as well as by mouse
- [x] Dropping a `.mid` on a lane still works as before
- [x] A loaded lane can be edited like any other

| ID | Item | Source | Kind | Lands in | Verification | Status |
|---|---|---|---|---|---|---|
| PS21 | The preview accepts only a `.mid`, onto one lane | groove-spec-loading: Loading a file in the web preview | `capability` | `webui/ui.js`, `webui/wasm-host.js`, `webui/mock-host.js`, `webui/bridge.schema.json` | A browser test drops and chooses the README's groove and finds three named lanes playing its hits; the `.mid` tests still pass | `done` |
| PS22 | A rejected file is ignored in silence | groove-spec-loading: Refusals are shown in words | `capability` | `webui/ui.js`, `webui/ui.css` | Browser tests read the 77-pulse message and the line and column for a file that is not JSON; text from a file is shown as text and never as markup | `done` |
| PS23 | Nothing shows that a loaded groove can be edited | groove-spec-loading: A loaded spec is an ordinary groove | `coverage` | `webui/tests/` | A browser test loads a spec, switches a step on, and hears it in the rendered notes | `done` |

## Milestone M003 — The plugin loads a spec

**Vision:** A person with a spec file loads it in their DAW as they would in the browser,
and finds it in the project when they come back.

**Branch:** milestone/M003-plugin-loads-specs
**Status:** done
**Demo:** Load a spec in Cubase, save, reopen, and hear the same accented rhythm.

### Slice M003/S03 — Poly reads version 2 of the language

**Depends:** M002/S02
**Validation:** format, unit, webui-e2e, e2e, guards, doc-discipline
**Plan:** M003-S03-plan.md
**Evidence:** evidence/M003-S03.md
**Status:** done

**Definition of Done**

- [x] The library is pinned at the commit `v2.1.0` names
- [x] In the browser, a small file with a very long name is refused with its place, and the
      engine still plays
- [x] Every groove-spec case that performs either plays exactly in Poly, or is refused for a
      pulse, a number of accent levels or an arrangement that Poly does not declare

| ID | Item | Source | Kind | Lands in | Verification | Status |
|---|---|---|---|---|---|---|
| PS27 | A file of 32 KB with a pattern name of 16,000 characters runs the browser's engine out of memory, and it never plays again. groove-spec `v2.1.0` limits a name to 128 characters. It also reads version 2, so the declaration and the conformance test have to say what Poly does with it. Added on 2026-12-24 | groove-spec-performance: Declared capabilities, Refusal instead of approximation | `bug` | `CMakeLists.txt`, `engine/src/groove_spec.cpp`, `tests/groove_spec_conformance_tests.cpp`, `webui/tests/spec-engine.spec.mjs`, `docs/groove-spec-parameters.md` | A browser test loads such a file, reads the refusal and then plays; the conformance test covers every case that performs | `done` |

### Slice M003/S01 — The plugin loads the same file with the same result

**Depends:** M003/S03
**Validation:** format, unit, rt-safety, webui-e2e, guards, doc-discipline
**Plan:** M003-S01-plan.md
**Evidence:** evidence/M003-S01.md
**Status:** done

**Definition of Done**

- [x] The plugin loads a spec, shows refusals and goes back through the same interface as
      the preview
- [x] For every document in a shared set, the preview and the plugin hold the same groove
      or show the same reasons
- [x] After a load, the audio thread plays the new groove without a block that mixes old
      and new lanes
- [x] Choosing any factory preset in the plugin gives the audio thread every lane of it

| ID | Item | Source | Kind | Lands in | Verification | Status |
|---|---|---|---|---|---|---|
| PS24 | The plugin has no way to load a spec. Every lane parameter has to reach the host as well as the engine, and the subdivision parameter rounds values it does not have | groove-spec-loading: Loading a file in the plugin | `capability` | `plugin/source/webui/web_ui_view.cpp`, `plugin/source/processor.cpp`, `webui/plugin-host.js`, `tests/bridge_contract_tests.cpp`, `tests/host/` | A host test loads each document of the set through the plugin and compares the notes it renders with the engine's own | `done` |
| PS28 | Choosing a preset in the plugin sends one message per lane through a slot that holds one. When they arrive between two audio blocks only the last lane's survives: 22 of 62 fixed-pattern lanes were wrong, in 16 of 56 presets. Found while planning; seen at the processor, not in Cubase | groove-spec-loading: Loading a file in the plugin | `bug` | `plugin/source/webui/web_ui_view.cpp`, `plugin/source/controller_base.cpp`, `tests/host/` | A host test applies every factory preset with no block between its messages and compares the whole scene | `done` |

### Slice M003/S02 — Cubase keeps it, and the guide explains it

**Depends:** M003/S01
**Validation:** format, unit, cubase-harness, site-unit, doc-conformance, doc-discipline
**Plan:** M003-S02-plan.md
**Evidence:** evidence/M003-S02.md
**Status:** done

**Definition of Done**

- [x] A spec loaded in Cubase plays the same hits and accents after save and reopen, shown
      by a named nightly run
- [x] The guide says how to load a spec, what Poly refuses, and where the language is
      described
- [x] The changelog and README say Poly plays groove specs

| ID | Item | Source | Kind | Lands in | Verification | Status |
|---|---|---|---|---|---|---|
| PS25 | Nothing shows that a loaded groove survives the project it is saved in | groove-spec-loading: A loaded groove is saved with the project | `coverage` | `tests/host/`, `tests/cubase/e2e/` | A host test saves and restores a loaded groove; a Cubase spec does so through a project, and the evidence names the nightly run | `done` |
| PS26 | A person with a spec file cannot learn from Poly's own documents that Poly plays it. Added in assessment; the vision does not mention it | Vision: Who it is for | `docs` | `site/src/content/docs/`, `README.md`, `CHANGELOG.md` | `doc-conformance` passes, and the page's example is a document a test loads | `done` |

## Sequencing

**M001/S01 needs nothing from groove-spec** and is independent of S02 and S03. S04 waits
for it so that one milestone run proves both.

**M001/S03 depends on S02**, which provides the library and the declaration. **S04 depends
on S03**, which provides the groove it renders.

**M002 depends on M001/S04**, so that no interface is built on a loader that is not proven.
Within it, S02 needs S01's exports.

**M003 depends on M002/S02** because it reuses the interaction and the messages settled
there. Within it, S03 comes first although it was added last: S01 puts the reader into a
person's DAW, and should not put the crash there too.

**groove-spec's own next milestone waits for M001 here**, not for M002 or M003.

**open-source-launch M011 is on hold until M003 is done.**

## Out of scope

- Writing a spec from a groove. Poly's state holds much that the language does not describe
- Accent levels and arrangements, which are version 2 of the language. Poly reads version 2
  and refuses these by name. A meter changes no hit, so a document that has one loads
- Editing a spec's formulas in Poly
- Raising the 8-lane or 64-step limits. The declaration states them
- Triplet and 1/32 pulses. Reaching them through `tempoMultiplier` needs its rounding
  measured first
- A general guide to adopting groove-spec. It belongs in groove-spec, written from what
  this programme learns
