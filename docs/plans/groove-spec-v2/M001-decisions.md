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
