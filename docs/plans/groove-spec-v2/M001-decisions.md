# Decisions — M001

Every question asked while planning this milestone, its answer, and every choice made on the
owner's behalf. Append only.

## 2026-12-24 — before planning

- **Q:** The ledger is not on `main`. Land it first, or cut M001 from its commit? — **A:** Land it
  first, through its own pull request.

## 2026-12-24 — planning M001/S01

- **Q:** Is the design approved: level *k* of *n* has strength (*n* − *k* + 1) / *n*, *n* being the
  longest accent list in the document? — **A:** Yes.
- **Q:** May the test build replace the installed plugin, with the old one kept, and the run pause
  while you listen? — **A:** Yes.
- **Deferred:** whether the loudness is right. It waits at the end of S01's task 2.
- **Decision:** the loader reads the document a second time to find the longest list — **Why:** a
  performance gives the levels its hits have, and not how many the document asked for.
- **Decision:** S01 also owes `site-unit` and `doc-conformance` — **Why:** the guide says Poly
  refuses more than one strength of accent, which S01 makes false.

## 2026-12-24 — planning M001/S02

- **Q:** Is the design approved: a button fills to its strength, a click steps 100, 75, 50, 25 per
  cent and off, and Shift-click or Delete clears it at once? — **A:** Yes.
- **Decision:** Backspace clears as Delete does — **Why:** a Mac's Delete key sends Backspace.
- **Decision:** the button keeps the keyboard's focus when the page redraws — **Why:** otherwise
  each press would lose the button, and a keyboard could not step through the strengths.

## 2026-12-24 — listening, M001/S01 task 2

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

## 2026-12-24 — replanning M001/S02

- **Decision:** an accent of strength 1.0, which presets and earlier projects hold, shows as
  strength 1 and is not changed until a person clicks it — **Why:** 1 is the nearest of the four.
  Stepping all the way round then gives the slightly louder strength 1 of a spec.

## 2026-12-24 — executing M001/S02

- **Decision:** the host test sends the editor's message to the audio thread, and not a click
  through the plugin's page — **Why:** the plan asked for the page, which no test can open without
  a window.
- **Decision:** the whole page puts the focus back, not only the open lane — **Why:** every change
  rebuilds all the lanes, so the button is gone before one lane is drawn.
- **Decision:** the heights show the strengths, and the numbers are in the tooltip and the name a
  screen reader speaks — **Why:** a lane can have 64 buttons, too narrow for a number.
