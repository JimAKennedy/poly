# Design — M002/S02, the piece renders exactly from any position

**Requirements:** `groove-spec-arrangements` in `openspec/changes/play-groove-spec-arrangements/`:
*Exact arrangement*, *The song position decides*, *No note is left sounding*, *A chosen start*,
*The end of a piece* and *A piece is safe on the audio thread*.

## One function, with no memory

`renderPiece(transport, piece, playback, out)` in `engine/src/piece.cpp` fills a buffer with the notes
of one audio block. It keeps nothing between calls, so where playback started and what the last block
was cannot matter. Every host calls it, so the position is worked out in one place.

`PiecePlayback` holds the start and whether the piece repeats.

For each entry that the block touches:

1. The block's edges are moved to the entry's own time, so its passage is asked for from pulse 0.
2. The existing `Engine::renderRange()` renders the passage. It is not changed.
3. A note is kept only if it lies inside the entry, and its song position lies inside the block. A
   note then belongs to one entry and one block, so none is lost or doubled at an edge.

- **Before the start and after the end** nothing plays. With repeat on, cycle *k* starts at *k* times
  the length, multiplied and never added up, so it does not drift.
- **A piece of silence** returns at once. Its entries could be tiny, and repeating them would take
  unbounded time on the audio thread.
- **Notes end inside their entry.** A note from a spec lasts half its pulse, and an entry lasts whole
  pulses of every lane it plays. A test holds this; M003 tests the note-offs the hosts send.
- **Macros do not apply**, as they do not to a loaded groove's lanes today.

`piece.cpp` and `piece.h` join the files the real-time safety check scans.

## Where a piece starts

Proposed: `PiecePlayback` keeps the chosen bar and the length of a bar when it was chosen. A piece set
to bar 3 in 4/4 starts 8 quarter notes into the song, and stays there if the time signature changes
later. The other way is to keep only the bar, and multiply it by the bar length of the moment. The
piece would then jump in the middle of a song that changes time signature, because Cubase tells a
plugin the current time signature and not the ones before it.

## Proof

- Every groove-spec case with an arrangement is rendered and compared with what the case expects,
  worked out in the test from the case's own text: 23 render, 3 are refused for length, 5 for a pulse
  Poly lacks.
- Random blocks, random starting points and jumps give the notes of one pass from the start.
- Altering an entry's start, its length or one accent makes the comparison fail.
