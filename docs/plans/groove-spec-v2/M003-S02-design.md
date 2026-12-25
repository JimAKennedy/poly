# Design — M003/S02, a person loads a piece and follows it

**Requirements:** `groove-spec-arrangements` in `openspec/changes/play-groove-spec-arrangements/`:
*A piece can be followed*, *A chosen start*, *The end of a piece* and *The same piece in both places*.
`groove-spec-performance`: *Declared capabilities*.

## What a person sees

A **Piece** button stands after A, B and Morph. It is disabled until a piece is loaded. The four are
one choice: A, B or Morph plays the scenes, and Piece plays the piece.

With Piece chosen, the lanes give way to the piece:

```
 Starts at bar [ 1 ]   [ Repeat ]                         README piece · 24 bars
 ┌──────────────┬──────────────────────┬───────┐
 │ A  8 bars    │ B  12 bars   ▏       │ A  4  │   entries, as wide as they are long
 └──────────────┴──────────────────────┴───────┘
 Passage B · playing, bar 5 of 12
 Kick   ■ · · · ■ · · · ■ · · · ■ · · ·
 Snare  · · · · ■ · · · · · · · ■ · · ·              steps, accents and the playing step
```

- The playing entry is marked, and its passage shown with the step each lane is on.
- Choosing an entry shows its passage. Playback shows its own again when it enters the next entry.
- Before the start it says when the piece starts, and after the end that it has ended.
- Lengths are in bars of the passage's own meter, or in beats if it has none.
- **Nothing in a passage can be edited.** Steps are pictures and not buttons. The preset, seed, morph
  and chain controls are hidden, since they change only scenes. The note map stays.
- The start is a number box and Repeat a button. Both work by keyboard.
- A MIDI file dropped here is refused with a reason, as there is no lane to drop it on.

Choosing a bar fixes the place in the song, using the song's time signature at that moment.

## Knowing where it is

`piecePositionAt()`, beside `renderPiece()`, turns a song position into the entry, the pass and the
place in it. Both use the same arithmetic, and a test compares them. The plugin publishes the full
song position to the page's side, which holds the piece and works out the rest. The position it
publishes now wraps every 128 beats, too short for a piece.

The played-notes column is left out of the piece's view: it is drawn from the scene renderer's
display data, which a piece does not have.

## Poly says that it plays arrangements

The declaration gains `arrangement`. The shared set of test documents gains the README's piece, a
7/8 passage between 4/4 ones, one refusal for each limit, and one for a pulse Poly lacks. Both hosts
are held to one file of expected results.

## Proof

- Browser tests play across an entry's edge and read the entry, lanes and steps shown.
- A walk with the Tab key reaches no control that edits a passage.
- Start and repeat are set by mouse and by keyboard and found in the notes, in both hosts.
