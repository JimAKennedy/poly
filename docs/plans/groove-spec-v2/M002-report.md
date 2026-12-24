# M002 — The engine plays an arrangement exactly

**Review-gate report.** Generated from the ledger, `git log`, the evidence files and
`M002-decisions.md`. `/jk:ship` is the next step, and it is the owner's to take.

**Vision:** Poly's rendered notes match groove-spec for every arrangement within its stated
limits, wherever playback starts and whatever the size of the audio blocks.

**Branch:** `milestone/M002-engine-plays-pieces`, local only, no pull request ·
**Ledger:** `docs/plans/groove-spec-v2/ledger.md`

## The result

The engine turns a groove-spec arrangement into a piece, or gives every reason it cannot, and renders
it from the song position alone. Of groove-spec's 31 cases with an arrangement, 23 render exactly, 3
are longer than Poly plays and 5 use a pulse it lacks. No person can load a piece yet: that is M003.

One thing changes for people now. A small file could stop the browser's engine until the page was
reloaded, and it is refused instead.

## Slices

| Slice | Title | Rows | Status |
|---|---|---|---|
| M002/S01 | A file becomes a piece, or a list of reasons | GV05, GV06, GV07, GV08 | done |
| M002/S02 | The piece renders exactly from any position | GV09, GV10, GV11, GV12, GV13 | done |

## Look at these twice

1. **The crash fix changes the loader people use today.** A document with an arrangement, or with more
   than 8 lanes, may now cost 2^20 pulses of work and no more. Such documents were refused anyway,
   so none that loaded is lost, but a very heavy one now says `too-much-work` and not what it lacks.
2. **The public issue in groove-spec** was filed from the owner's account:
   [issue 15](https://github.com/JimAKennedy/groove-spec/issues/15). It asks for three things, one of
   them, a list of the document's lanes, not discussed beforehand.
3. **A start bar does not follow a change of time signature.** This was the owner's choice. M003 has to
   show it in a way that makes sense when the project has moved to another time signature.
4. **Nothing has been heard.** A piece has been compared note by note and never played through the
   plugin, a browser or Cubase, because no host plays one yet.
5. **The time a block takes was not measured.** `renderPiece()` looks at every entry in every block.
   GV18 in M003 owes the figure.
6. **`renderPiece()` is not in the browser's engine yet**: nothing there calls it, so the linker leaves
   it out. The 13 KB the engine grew by is the loader.

## Found by breaking it on purpose

- The first renderer visited billions of repeats of a very short silent passage, for 5.4 seconds, and
  its test passed. Both were corrected.
- The allowance for rounding had no test that needed it. The property test now ends some blocks on a
  note and just past it, and fails without the allowance.

## Definition of done

**M002/S01**

- [x] One function turns a document with an arrangement into a piece with lane names and notices,
      or every reason it cannot
- [x] Nine passages, 65 entries and a piece over the greatest length are each refused with the
      need and the limit
- [x] A piece at every limit loads in the browser's engine, which still renders afterwards
- [x] A person who loads an arrangement is still told that Poly does not play one

**M002/S02**

- [x] Of the 26 cases that need an arrangement and use Poly's pulses, 23 render exactly and three
      are refused for their length; the test asserts both counts
- [x] Random block sizes and random starting points give the notes that one pass from the start
      gives, with repeat off and on
- [x] The test fails when an entry's start, a cut-off or one accent is altered
- [x] groove-spec has an issue for anything awkward found, its undeclared limits included

## Validation

Each token's last run.

| Token | S01 | S02 |
|---|---|---|
| `format` | exit 0 | exit 0 |
| `unit` | exit 0, 820 passed | exit 0, 832 passed |
| `engine-isolation` | exit 0, 665 passed | exit 0, 677 passed |
| `rt-safety` | exit 0 | exit 0 |
| `webui-e2e` | exit 0, 456 passed | exit 0, 456 passed (extra) |
| `doc-discipline` | exit 0 | exit 0 |
| `guards` | exit 0 (extra) | exit 0 (extra) |
| `doc-conformance`, `site-unit` | not run | exit 0 (extra) |

`e2e`, `pluginval` and the Cubase nightly have not run on this branch. No slice owes them.

## Traceability

| Commit | Subject | Slice | Rows |
|---|---|---|---|
| `9c849f7` | docs(plans): design and plan groove-spec-v2 M002 | M002/S01, M002/S02 | — |
| `87b7829` | fix(engine): refuse a groove spec that would exhaust the browser's memory | M002/S01 | — |
| `4e6f874` | feat(engine): load a groove-spec arrangement as a piece | M002/S01 | GV05, GV06, GV07 |
| `152f8c6` | feat(webui): the browser's engine can hold a piece | M002/S01 | GV08 |
| `d929401` | feat(engine): render a piece exactly | M002/S02 | GV09 |
| `31d4e61` | feat(engine): play a piece from any position, start and repeat | M002/S02 | GV10, GV11, GV12 |
| `d4c5305` | docs: describe pieces and report their limits to groove-spec | M002/S02 | GV13 |

**Untraced commits:** none. The commit that adds this report is not listed.

## Decisions

The contents of `M002-decisions.md`:

### 2026-12-24 — planning M002/S01

- **Q:** Are the designs of both slices approved, with 8 passages, 64 entries and at most 4,096 whole
  notes? — **A:** Yes, both.
- **Q:** A small file can already run the browser's engine out of memory. Fix it in this slice, in a
  pull request of its own first, or only in the new loader? — **A:** In this slice, for both loaders.
- **Decision:** both slices are architectural, with a design each — **Why:** a piece and its renderer
  are new parts of the engine that M003 builds on.
- **Decision:** the work limit is 2^20 pulses, for an arrangement or for more than 8 lanes — **Why:**
  memory was measured at no more than 6 bytes for each, which leaves 9 MB of the browser's 16. One
  groove of 8 lanes or fewer keeps its limit, so every file that loads today still loads.

### 2026-12-24 — planning M002/S02

- **Q:** If a piece starts at bar 3 in 4/4 and the project's time signature changes later, does the
  start stay or follow the bar? — **A:** It stays put.
- **Q:** May the run file an issue in the groove-spec repository about limits a declaration cannot
  state? — **A:** Yes, with the memory finding if it belongs there.
- **Decision:** `renderPiece()` gives notes and not the display's emissions — **Why:** no interface
  shows a piece until M003, which decides what it needs.

### 2026-12-24 — executing M002

- **Decision:** `docs/testing-strategy.md` is declared not affected by the new test files — **Why:**
  the rule that asks says that a file added to an existing test binary changes no category.
- **Decision:** `renderPiece()` returns at once for a piece in which nothing can sound — **Why:** a
  test found that repeating a very short silent passage held the renderer for seconds.
- **Decision:** the groove-spec issue also asks that a performance list the document's lanes —
  **Why:** Poly has to read the text twice to keep them in order.
