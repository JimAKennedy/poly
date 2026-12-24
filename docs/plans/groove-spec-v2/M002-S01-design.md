# Design — M002/S01, a file becomes a piece

**Requirements:** `groove-spec-arrangements` in `openspec/changes/play-groove-spec-arrangements/`:
*Stated limits*, *A lane is one lane throughout*, and the loading half of *Exact arrangement*.

## What a piece is

`engine/include/poly/piece.h` defines plain data of a fixed size, with nothing in it that allocates:

- `Piece`: up to 8 passages, each an ordinary `GrooveState`; up to 64 entries; and its length.
- `PieceEntry`: which passage, where it starts and how long it lasts, in quarter notes from the
  start of the piece. An entry ends exactly where the next one starts.

A passage is a `GrooveState` so that the engine's own renderer plays it, and so that copying one to
a scene in M003 is an assignment. A lane has one index, note and name in every passage. In a passage
that does not play it, it is switched off and keeps its note.

A piece is about 150 KB, and the browser's stack is 64 KB, so a piece is always made on the heap and
never passed by value.

## Loading

`loadGroovePiece(document)`, in `groove_spec.h`, gives the piece with its lane names, passage names
and notices, or every reason it cannot be played.

- It checks the document against Poly's own declaration with arrangements allowed. The declaration
  itself, and `loadGrooveSpec()`, still say that Poly plays none. M003 changes that.
- The lanes are in the order the document declares them. The library's result gives only the lanes
  each passage plays, so the document is read once more for the order.
- Poly checks three limits itself, because the declaration cannot state them. Each refusal names
  what the piece needs and what Poly has:

| Limit | Value | Kind of refusal |
|---|---|---|
| Passages, used or not | 8 | `too-many-passages` |
| Entries | 64 | `too-many-entries` |
| Length | 4,096 whole notes | `too-long` |

- They are reported together with whatever else is missing.
- A document with no arrangement is refused by this function as `no-arrangement`. M003 decides
  which of the two loaders a file goes to.

## Memory in the browser

The library works out every lane of every passage before it checks any limit. **Measured on
2026-12-24 in the committed engine, this already fails:** an arrangement of 3 passages with 8 lanes
of 65,536 pulses, about 2 KB of text, ends in `Aborted(OOM)` when it should be refused. So does one
groove with 24 such lanes. The engine then stays dead until the page is reloaded.

The library takes a limit on its work, and memory was measured at no more than 6 bytes for each unit.
Both loaders give it 2^20 units, about 6.3 MB, for an arrangement or for more than 8 lanes. One
groove of 8 lanes or fewer keeps today's limit, so no file that loads today is refused. The largest
arrangement in groove-spec's cases has 52 pulses in all its lanes.

## The browser's engine

One new export, `poly_load_piece`, loads a piece and keeps it. It reports refusals through the
functions `poly_load_spec` uses. Nothing plays it and no page calls it until M003; the browser test
does, to prove that a piece at every limit fits.
