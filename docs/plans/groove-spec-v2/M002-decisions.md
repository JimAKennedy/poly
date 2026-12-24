# Decisions — M002

Every question asked while planning this milestone, its answer, and every choice made on the
owner's behalf. Append only.

## 2026-12-24 — planning M002/S01

- **Q:** Are the designs of both slices approved, with 8 passages, 64 entries and at most 4,096 whole
  notes? — **A:** Yes, both.
- **Q:** A small file can already run the browser's engine out of memory. Fix it in this slice, in a
  pull request of its own first, or only in the new loader? — **A:** In this slice, for both loaders.
- **Decision:** both slices are architectural, with a design each — **Why:** a piece and its renderer
  are new parts of the engine that M003 builds on.
- **Decision:** the work limit is 2^20 pulses, for an arrangement or for more than 8 lanes — **Why:**
  memory was measured at no more than 6 bytes for each, which leaves 9 MB of the browser's 16. One
  groove of 8 lanes or fewer keeps its limit, so every file that loads today still loads.

## 2026-12-24 — planning M002/S02

- **Q:** If a piece starts at bar 3 in 4/4 and the project's time signature changes later, does the
  start stay or follow the bar? — **A:** It stays put.
- **Q:** May the run file an issue in the groove-spec repository about limits a declaration cannot
  state? — **A:** Yes, with the memory finding if it belongs there.
- **Decision:** `renderPiece()` gives notes and not the display's emissions — **Why:** no interface
  shows a piece until M003, which decides what it needs.

## 2026-12-24 — executing M002

- **Decision:** `docs/testing-strategy.md` is declared not affected by the new test files — **Why:**
  the rule that asks says that a file added to an existing test binary changes no category.
- **Decision:** `renderPiece()` returns at once for a piece in which nothing can sound — **Why:** a
  test found that repeating a very short silent passage held the renderer for seconds.
- **Decision:** the groove-spec issue also asks that a performance list the document's lanes —
  **Why:** Poly has to read the text twice to keep them in order.
