---
class: gated
---

# Groove spec version 2 — delivery ledger

**Source:** openspec/changes/archive/2026-12-24-play-groove-spec-arrangements/
**Slug:** groove-spec-v2

Poly plays the two parts of [groove-spec](https://github.com/JimAKennedy/groove-spec)
version 2 that it refuses today: accents of several strengths, and arrangements of passages.
The change named above says what Poly must do; this ledger says how it is delivered and
proven. The case for it, and the measurements, are in [the vision](vision.md). An
arrangement that Poly holds is called a piece.

## Reconciliation, before any structure

The vision's 8 success criteria, 7 traps and 10 decisions were checked against Poly's `main`
at `9c1d29f` and groove-spec `v2.1.0` on 2026-12-24.

| | |
|---|---|
| Already satisfied | 0. The engine already plays and saves accents of any strength, which leaves the loader and the editor |
| Partly satisfied | 1. "Everything sounds as it did" has tests for today's behaviour and none for this work |
| Contradicted by the code | 1. A piece cannot be a further value of the scene selector: that is an automation parameter of three values, and a fourth would turn saved automation for scene B into Morph |
| Outstanding | 23 |
| Missing from the vision | MIDI export, which renders one scene; and the audio thread's copy of all the scenes in every block, which a piece must stay out of |

**Taken on 2026-12-24 by the owner:** the three milestones and eight slices below; passages
are played and shown but not edited in place, against the vision's proposal; a piece has a
start bar and can be exported. The change's `design.md` lists every decision, and which of
them are still proposals.

## Milestone M001 — Accents have levels

**Vision:** A person hears the difference between a spec's major and minor accents, and sees
it in the editor.

**Branch:** milestone/M001-accent-levels
**Status:** done
**Demo:** Load a hat with a major accent on beat 1 and a minor one on beat 3, and hear and see
both in the plugin.

### Slice M001/S01 — A spec's accent levels are heard

**Plan:** M001-S01-plan.md
**Validation:** format, unit, engine-isolation, webui-e2e, guards, site-unit, doc-conformance, doc-discipline
**Evidence:** evidence/M001-S01.md
**Status:** done

**Definition of Done**

- [x] The 19 groove-spec cases that need only more accent levels render with the right hits and
      levels, read from rendered notes, and the count of cases is asserted
- [x] Every document that loaded before renders the same notes as before, at the velocities
      the owner chose
- [x] A list of five accents is refused, naming 5 and 4
- [x] The owner has listened to two, three and four levels in Cubase and agreed the loudness

| ID | Item | Source | Kind | Lands in | Verification | Status |
|---|---|---|---|---|---|---|
| GV01 | The loader writes every accent at full strength, whatever its level | groove-spec-performance: Accent levels are heard | `capability` | `engine/src/groove_spec.cpp`, `tests/groove_spec_conformance_tests.cpp`, `webui/poly_engine.js`, `webui/poly_engine.wasm` | The conformance test compares each hit's level with its velocity, and is seen red with two levels swapped | `done` |
| GV02 | Poly declares one accent level and refuses more. The shared test set expects that refusal | groove-spec-performance: Refusal instead of approximation | `capability` | `engine/src/groove_spec.cpp`, `tests/fixtures/`, `docs/groove-spec-parameters.md` | Tests load four levels and refuse five; the plugin and the preview agree on the shared set | `done` |
| GV03 | The velocities, 108 and 94 for two levels, are calculated and nobody has heard them | Vision: Decision 1 | `coverage` | `evidence/M001-S01.md` | The evidence records what the owner heard and the numbers agreed | `done` |

### Slice M001/S02 — The editor shows and sets four strengths

**Depends:** M001/S01
**Validation:** format, unit, webui-e2e, e2e, guards, doc-discipline
**Plan:** M001-S02-plan.md
**Evidence:** evidence/M001-S02.md
**Status:** done

**Definition of Done**

- [x] A major and a minor accent look different without relying on colour alone
- [x] Mouse and keyboard step an accent through four strengths and off, in the preview and the
      plugin
- [x] A loaded strength changes only when a person changes it
- [x] The UI guide and the changelog describe the strengths

| ID | Item | Source | Kind | Lands in | Verification | Status |
|---|---|---|---|---|---|---|
| GV04 | An accent button is on or off. One click on a minor accent loses it, and the next makes it a major one | groove-spec-loading: Accent strengths are shown and set | `capability` | `webui/ui.js`, `webui/ui.css`, `docs/ui-guide.md`, `CHANGELOG.md` | Browser tests load two levels, read both from the page, and step through every strength by mouse and by keyboard | `done` |

## Milestone M002 — The engine plays an arrangement exactly

**Vision:** Poly's rendered notes match groove-spec for every arrangement within its stated
limits, wherever playback starts and whatever the size of the audio blocks.

**Branch:** milestone/M002-engine-plays-pieces
**Status:** done
**Demo:** A test renders the README's three entries and finds each passage starting on its own
pulse 0, at sixteenths 0, 128 and 320.

### Slice M002/S01 — A file becomes a piece, or a list of reasons

**Depends:** M001/S01
**Validation:** format, unit, engine-isolation, rt-safety, webui-e2e, doc-discipline
**Plan:** M002-S01-plan.md
**Evidence:** evidence/M002-S01.md
**Status:** done

**Definition of Done**

- [x] One function turns a document with an arrangement into a piece with lane names and notices,
      or every reason it cannot
- [x] Nine passages, 65 entries and a piece over the greatest length are each refused with the
      need and the limit
- [x] A piece at every limit loads in the browser's engine, which still renders afterwards
- [x] A person who loads an arrangement is still told that Poly does not play one

| ID | Item | Source | Kind | Lands in | Verification | Status |
|---|---|---|---|---|---|---|
| GV05 | The loader reads a performance's lanes and ignores its passages and arrangement | groove-spec-arrangements: Exact arrangement | `capability` | `engine/include/poly/`, `engine/src/groove_spec.cpp`, `tests/` | A test loads the README's piece and compares its passages, starts and lengths with groove-spec's | `done` |
| GV06 | groove-spec's declaration says whether an engine performs arrangements and not how many passages, entries or bars it holds, so Poly has to check them | groove-spec-arrangements: Stated limits | `capability` | the loader, `docs/groove-spec-parameters.md` | Tests meet each limit and pass it by one | `done` |
| GV07 | Notes and names are given out once for a whole groove. In a piece they have to agree across passages | groove-spec-arrangements: A lane is one lane throughout | `capability` | the loader | A test loads a lane into two passages and finds one note and one name | `done` |
| GV08 | Eight grooves are about 150 KB, in a browser engine whose memory cannot grow | Vision: Decision 9 | `coverage` | `webui/tests/spec-engine.spec.mjs` | The browser test loads a piece at the limits and then renders; the evidence records peak memory | `done` |

### Slice M002/S02 — The piece renders exactly from any position

**Depends:** M002/S01
**Validation:** format, unit, engine-isolation, rt-safety, doc-discipline
**Plan:** M002-S02-plan.md
**Evidence:** evidence/M002-S02.md
**Status:** done

**Definition of Done**

- [x] Of the 26 cases that need an arrangement and use Poly's pulses, 23 render exactly and three
      are refused for their length; the test asserts both counts
- [x] Random block sizes and random starting points give the notes that one pass from the start
      gives, with repeat off and on
- [x] The test fails when an entry's start, a cut-off or one accent is altered
- [x] groove-spec has an issue for anything awkward found, its undeclared limits included

| ID | Item | Source | Kind | Lands in | Verification | Status |
|---|---|---|---|---|---|---|
| GV09 | A lane's position comes from the song's. Nothing makes a pattern start afresh at an entry | groove-spec-arrangements: Exact arrangement | `capability` | `engine/include/poly/`, `engine/src/`, `tests/groove_spec_conformance_tests.cpp` | The conformance test over every case with an arrangement | `done` |
| GV10 | The scene chain starts from wherever playback began and changes only between blocks. A piece must do neither | groove-spec-arrangements: The song position decides | `capability` | `engine/src/`, `tests/` | A property test over random blocks and starts, seen red with the change of entry delayed to a block's edge | `done` |
| GV11 | A piece needs a start other than the song's own | groove-spec-arrangements: A chosen start | `capability` | `engine/src/`, `tests/` | A test starts a piece at bar 3, in 4/4 and in 7/8, and finds silence and then the first entry | `done` |
| GV12 | The language leaves the end to the engine | groove-spec-arrangements: The end of a piece | `capability` | `engine/src/`, `tests/` | Tests render past the end with repeat off and on, for a piece whose length is not whole bars | `done` |
| GV13 | groove-spec has no way to declare limits on passages, entries or length | Vision: Traps | `docs` | an issue in groove-spec | The evidence links the issue | `done` |

## Milestone M003 — A person loads and follows a piece

**Vision:** A person loads a piece in the browser or in Cubase, sees which passage is playing,
and finds it there when they reopen the project.

**Branch:** milestone/M003-load-and-follow-pieces
**Status:** done
**Demo:** Load the README's piece in Cubase, watch it move from A to B, save, reopen, and hear
the same piece.

### Slice M003/S01 — The plugin and the browser's engine hold and play a piece

**Depends:** M002/S02
**Validation:** format, unit, rt-safety, webui-e2e, guards, doc-discipline
**Evidence:** evidence/M003-S01.md
**Plan:** M003-S01-plan.md
**Status:** done

**Definition of Done**

- [x] The plugin and the browser's engine play a piece with the notes M002 proved, and a separate
      switch chooses it or the scenes
- [x] Saving and restoring keeps the piece, its start, its repeat and the choice
- [x] State saved by earlier versions loads and renders as before, and so does automation of the
      scene selector
- [x] Going back restores what a load replaced, for every pairing of groove and piece
- [x] No piece is copied on the audio thread in every block

| ID | Item | Source | Kind | Lands in | Verification | Status |
|---|---|---|---|---|---|---|
| GV14 | Nothing chooses between scenes and a piece, and a fourth value of the scene selector would break saved automation | groove-spec-arrangements: A piece stands beside the scenes | `capability` | `plugin/source/`, `engine/src/wasm_api.cpp`, `webui/wasm-host.js` | Host and browser tests play each in turn; a test replays all three saved values of the scene selector | `done` |
| GV15 | State has room for two grooves | groove-spec-arrangements: A piece is saved with the project | `capability` | `engine/include/poly/state_io*.h`, `tests/` | A round trip of a piece at the limits; stored states of earlier versions load unchanged; damaged state is refused or made safe | `done` |
| GV16 | Going back restores one scene | groove-spec-loading: One step back | `capability` | `engine/src/groove_spec.cpp`, `plugin/source/`, `webui/wasm-host.js` | Tests load groove over groove, piece over none, piece over piece, and each over the other, and go back | `done` |
| GV17 | Loading a groove says nothing about a chosen piece | groove-spec-loading: Loading replaces the active scene only | `capability` | `engine/src/groove_spec.cpp`, `tests/` | A test loads a groove while a piece is chosen, and finds the scenes chosen and the piece unchanged | `done` |
| GV18 | The audio thread copies all the scenes in every block, and receives a groove whole | groove-spec-arrangements: A piece is safe on the audio thread | `capability` | `plugin/source/processor.cpp`, `tests/host/` | `rt-safety` passes, a host test replaces a piece during playback, and the evidence gives the time of a block with and without one | `done` |
| GV19 | The plugin sends note-offs itself, and a passage can end while its notes sound | groove-spec-arrangements: No note is left sounding | `coverage` | `plugin/source/processor.cpp`, `webui/wasm-host.js`, `tests/host/` | Host and browser tests pair every note-on with a note-off across entries, at the end, and when the choice changes | `done` |

### Slice M003/S02 — A person loads a piece and follows it

**Depends:** M003/S01
**Plan:** M003-S02-plan.md
**Validation:** format, unit, webui-e2e, e2e, guards, doc-discipline
**Evidence:** evidence/M003-S02.md
**Status:** done

**Definition of Done**

- [x] A person loads the README's piece by dropping or choosing it, in the preview and the plugin,
      and hears it
- [x] The page shows the passages, the order and lengths, the lanes of each, and the entry that is
      playing
- [x] The start and repeat can be set by mouse and keyboard
- [x] No control that would edit a passage is offered while a piece is shown
- [x] Poly declares arrangements, and the shared test set gives the same notes or reasons in both
      places

| ID | Item | Source | Kind | Lands in | Verification | Status |
|---|---|---|---|---|---|---|
| GV20 | Poly declares that it performs no arrangement | groove-spec-performance: Declared capabilities | `capability` | `engine/src/groove_spec.cpp`, `docs/groove-spec-parameters.md` | The declaration test passes, and the README's piece loads from a file | `done` |
| GV21 | The page draws one groove, from the song's own position | groove-spec-arrangements: A piece can be followed | `capability` | `webui/ui.js`, `webui/ui.css`, `webui/bridge.schema.json`, `plugin/source/webui/` | Browser tests play across an entry's edge and read the entry, lanes and step shown; nothing editable is reachable by keyboard | `done` |
| GV22 | Nothing lets a person set where a piece starts or whether it repeats | Vision: Decisions 6 and 7 | `capability` | `webui/ui.js`, `plugin/source/webui/` | Browser and host tests set both and find them in the rendered notes | `done` |
| GV23 | Two hosts could load different pieces | groove-spec-arrangements: The same piece in both places | `coverage` | `tests/fixtures/`, `webui/tests/spec-parity.spec.mjs`, `tests/host/` | The shared set gains arrangements, and both hosts match its expected notes and reasons | `done` |
| GV24 | Editing a passage in place. **Accepted:** the owner chose copying to a scene, which GV25 delivers. It can be added later | Vision: Decision 8 | `capability` | — | The owner's answer of 2026-12-24 | `accepted` |

### Slice M003/S03 — A passage goes to a scene, and a piece goes to MIDI

**Depends:** M003/S02
**Plan:** M003-S03-plan.md
**Validation:** format, unit, webui-e2e, e2e, guards, doc-discipline
**Evidence:** evidence/M003-S03.md
**Status:** done

**Definition of Done**

- [x] A person copies a passage to scene A or B, and edits and hears it there, with the piece
      unchanged
- [x] Exporting with a piece chosen writes the whole piece once, at its own length
- [x] Exporting with the scenes chosen writes what it wrote before

| ID | Item | Source | Kind | Lands in | Verification | Status |
|---|---|---|---|---|---|---|
| GV25 | A passage cannot be edited, so there has to be a way to take one out | groove-spec-arrangements: Copying a passage to a scene | `capability` | `engine/src/`, `webui/ui.js`, `webui/wasm-host.js`, `plugin/source/webui/` | Tests copy each passage to each scene, compare rendered notes, edit one, and render the piece again | `done` |
| GV26 | A copied passage and a loaded groove have to be editable, and a piece not | groove-spec-loading: A loaded spec is an ordinary groove | `coverage` | `webui/tests/` | A browser test edits a copied passage and hears the change | `done` |
| GV27 | MIDI export renders one scene, for at most 256 bars | groove-spec-arrangements: Exporting a piece | `capability` | `engine/src/offline_render.cpp`, `engine/include/poly/offline_render.h`, `plugin/source/webui/web_ui_view.cpp` | A test exports the README's piece and compares the file's notes with the rendered ones, and a piece longer than 256 bars is complete | `done` |

### Slice M003/S04 — Cubase keeps it, and the guide explains it

**Depends:** M003/S02
**Plan:** M003-S04-plan.md
**Validation:** format, unit, cubase-harness, site-unit, doc-conformance, doc-discipline
**Evidence:** evidence/M003-S04.md
**Status:** done

**Definition of Done**

- [x] A piece loaded in Cubase plays the same after save and reopen, and from the middle, shown by
      a named nightly run
- [x] The guide says how to load and follow a piece, what Poly's limits are, and how it differs from
      the scene chain
- [x] The changelog and README say that Poly plays pieces
- [x] The evidence says whether version 2 of the language needs changing

| ID | Item | Source | Kind | Lands in | Verification | Status |
|---|---|---|---|---|---|---|
| GV28 | Nothing shows that a DAW project keeps a piece, or that locating into one works | Vision: What success looks like | `coverage` | `tests/cubase/e2e/` | A Cubase test saves, reopens and locates; the evidence names the nightly run | `done` |
| GV29 | A person cannot learn from Poly's documents that it plays arrangements | Vision: Who it is for | `docs` | `site/src/content/docs/`, `docs/ui-guide.md`, `docs/cubase-workflow.md`, `README.md`, `CHANGELOG.md` | `doc-conformance` passes, and the guide's example is a document a test loads | `done` |
| GV30 | groove-spec's next milestone waits until Poly performs version 2 | Vision: Sequencing | `docs` | `evidence/M003-S04.md` | The evidence says so. The owner lifts the hold in groove-spec's own repository | `done` |

## Sequencing

**M001/S02 depends on S01**, which puts the first graded accents in a groove to show.

**M002 depends on M001/S01**, because the conformance test reads levels from velocities, and
one arrangement case has two levels. It does not need the editor. Within it, S02 renders the
piece S01 builds.

**M003 depends on M002/S02**, so that no interface or saved state is built on timing that is
not proven. S02 needs S01's piece in both hosts. S03 and S04 each need S02 and not each other.

**M001 and M002 come before open-source-launch M011 resumes, and M003 soon after them.**
groove-spec's next milestone waits for all three.

**The change `play-groove-specs` is archived first.** This change modifies its requirements,
and cannot be archived until they are in `openspec/specs/`.

## Out of scope

- Version 3 of groove-spec, in which a groove changes over time
- Triplets and other pulses Poly lacks. 13 of groove-spec's cases stay refused for them
- Raising the 8-lane or 64-step limits
- Writing a spec from a groove, or writing an arrangement in Poly
- Replacing or changing the scene chain
- Showing the meter. It changes no hit
