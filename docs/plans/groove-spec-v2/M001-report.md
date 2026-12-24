# M001 — Accents have levels

**Review-gate report.** Generated from the ledger, `git log`, the evidence files and
`M001-decisions.md`. `/jk:ship` is the next step, and it is the owner's to take.

**Vision:** A person hears the difference between a spec's major and minor accents, and sees
it in the editor.

**Branch:** `milestone/M001-accent-levels`, local only, no pull request ·
**Ledger:** `docs/plans/groove-spec-v2/ledger.md`

## The result

A groove spec may give a lane up to four strengths of accent. They play at velocities 110, 90, 80
and 72 over plain hits at 64, which the owner chose by ear in Cubase. Poly renders 84 of
groove-spec's 123 performing cases exactly, up from 65. In the editor an accent button is filled to
its strength, and a click steps it through the four and off.

## Slices

| Slice | Title | Rows | Status |
|---|---|---|---|
| M001/S01 | A spec's accent levels are heard | GV01, GV02, GV03 | done |
| M001/S02 | The editor shows and sets four strengths | GV04 | done |

## Look at these twice

1. **A spec with one accent sounds different from before**: 110 over 64, not 108 over 80. A groove
   already loaded into a project keeps its old velocities until its file is loaded again.
2. **The owner's numbers left out beats 2 and 4.** The third and fourth strengths, 80 and 72, are how
   that gap was read. The owner heard them and agreed.
3. **An accent may now be stronger than 1 in the engine.** Presets and existing projects do not use
   it. An older Poly that opens a newer project plays the strongest accent at 102.
4. **Clicking an accent works differently for everyone**, spec or not: it takes five clicks to go
   round, and Shift-click or Delete to clear. An accent from a preset, once clicked round, comes back
   slightly louder than it was.
5. **The new editor has not been tried in Cubase.** The build the owner heard was S01's. No test
   covers the few lines of `web_ui_view.cpp` that turn a click into a message.
6. **The Cubase nightly has not run on this branch.** Its expected velocities changed here, and only
   its type check and unit tests have run.
7. **`wasm-freshness` will fail until this deploys**, and by hand afterwards for two trailing spaces
   in `poly_engine.js`, as it does for `main`.

## Found and left alone

- **`every-card-plays.spec.ts` fails now and then with eight browsers at once**, on `main` as often
  as here: 82 and 77 times in 200. With one it does not. It failed one of the two full `e2e` runs.

## Definition of done

**M001/S01**

- [x] The 19 groove-spec cases that need only more accent levels render with the right hits and
      levels, read from rendered notes, and the count of cases is asserted
- [x] Every document that loaded before renders the same notes as before, at the velocities
      the owner chose
- [x] A list of five accents is refused, naming 5 and 4
- [x] The owner has listened to two, three and four levels in Cubase and agreed the loudness

**M001/S02**

- [x] A major and a minor accent look different without relying on colour alone
- [x] Mouse and keyboard step an accent through four strengths and off, in the preview and the
      plugin
- [x] A loaded strength changes only when a person changes it
- [x] The UI guide and the changelog describe the strengths

## Validation

Each token's last run.

| Token | Result | Slice |
|---|---|---|
| `unit` | 809 passed | S02 |
| `engine-isolation` | 654 passed | S01 |
| `webui-e2e` | 451 passed | S02 |
| `e2e` | exit 0, all ten runs, on the second attempt | S02 |
| `site-unit` | 448 passed | S01 |
| `format`, `guards`, `doc-discipline` | exit 0 | S02 |
| `doc-conformance` | exit 0 | S01 |
| `rt-safety` (extra) | exit 0 | S01 |

## Traceability

The commits are named by subject, because the squash merge replaces their SHAs.

- docs(plans): plan groove-spec-v2 M001 — M001/S01, M001/S02
- feat(engine): play up to four accent levels from a groove spec — M001/S01 — GV01, GV02
- feat(engine): give groove-spec accents the loudness chosen by ear — M001/S01 — GV01, GV03
- docs(plans): replan the accent editor around the four strengths — M001/S02
- feat(webui): show and set four accent strengths — M001/S02 — GV04

Untraced commits: none.

## Decisions

### 2026-12-24 — before planning

- **Q:** The ledger is not on `main`. Land it first, or cut M001 from its commit? — **A:** Land it
  first, through its own pull request.

### 2026-12-24 — planning M001/S01

- **Q:** Is the design approved: level *k* of *n* has strength (*n* − *k* + 1) / *n*, *n* being the
  longest accent list in the document? — **A:** Yes.
- **Q:** May the test build replace the installed plugin, with the old one kept, and the run pause
  while you listen? — **A:** Yes.
- **Deferred:** whether the loudness is right. It waits at the end of S01's task 2.
- **Decision:** the loader reads the document a second time to find the longest list — **Why:** a
  performance gives the levels its hits have, and not how many the document asked for.
- **Decision:** S01 also owes `site-unit` and `doc-conformance` — **Why:** the guide says Poly
  refuses more than one strength of accent, which S01 makes false.

### 2026-12-24 — planning M001/S02

- **Q:** Is the design approved: a button fills to its strength, a click steps 100, 75, 50, 25 per
  cent and off, and Shift-click or Delete clears it at once? — **A:** Yes.
- **Decision:** Backspace clears as Delete does — **Why:** a Mac's Delete key sends Backspace.
- **Decision:** the button keeps the keyboard's focus when the page redraws — **Why:** otherwise
  each press would lose the button, and a keyboard could not step through the strengths.

### 2026-12-24 — listening, M001/S01 task 2

- **Q:** Are 108, 101, 94 and 87 over 80 clear? — **A:** Three levels are good and four are not
  clear. Lower the plain hits and make more range.
- **Q:** Four levels at 102, 92, 83 and 73 over 64, the rest unchanged? — **A:** Make more room for
  every number of levels: plain hits 64, beat 1 at 110, beat 3 at 90, the other eighths at 80.
- **Decision:** the four levels are 110, 90, 80 and 72 — **Why:** the answer left out beats 2 and 4,
  which lie between beat 3 and the eighths. At 85 they would have been too close to both.
- **Decision:** a level has one velocity in every document, so the longest list no longer matters —
  **Why:** the chosen numbers are the same for every number of levels.
- **Decision:** an accent's strength may reach 1.25 and not only 1 — **Why:** 110 over 64 cannot be
  reached otherwise, and a larger boost would have changed the presets.
- **Q:** With those numbers, and a single accent now 110 over 64: how do the files sound? — **A:**
  Fine. This replaces the promise that a document with one level keeps its velocities.
- **Q:** May the editor step through these four strengths, numbered 1 to 4, and then off, in place
  of percentages? — **A:** Yes.

### 2026-12-24 — replanning M001/S02

- **Decision:** an accent of strength 1.0, which presets and earlier projects hold, shows as
  strength 1 and is not changed until a person clicks it — **Why:** 1 is the nearest of the four.
  Stepping all the way round then gives the slightly louder strength 1 of a spec.

### 2026-12-24 — executing M001/S02

- **Decision:** the host test sends the editor's message to the audio thread, and not a click
  through the plugin's page — **Why:** the plan asked for the page, which no test can open without
  a window.
- **Decision:** the whole page puts the focus back, not only the open lane — **Why:** every change
  rebuilds all the lanes, so the button is gone before one lane is drawn.
- **Decision:** the heights show the strengths, and the numbers are in the tooltip and the name a
  screen reader speaks — **Why:** a lane can have 64 buttons, too narrow for a number.
