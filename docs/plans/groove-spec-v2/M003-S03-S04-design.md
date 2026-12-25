# Design — M003/S03 and S04

Both are bounded: each extends something that exists.

## S03 — a passage goes to a scene, and a piece goes to MIDI

- Each passage shown has **Copy to A** and **Copy to B**. Copying replaces that scene, gives the lanes
  their names, and chooses the scene, so that the person is looking at what can now be edited. The
  piece is unchanged and one press away.
- **Go back** undoes a copy, as it undoes a load. A scene is never lost without a way back.
- **Export** with Piece chosen writes the whole piece once, from the first entry, at its own length.
  The start bar and Repeat do not change the file. It is not cut at 256 bars. With the scenes chosen,
  the file is byte for byte what it was.

## S04 — Cubase keeps it, and the guide explains it

- The Cubase test loads a piece through the editor, saves, reopens in a fresh Cubase, and compares the
  notes heard with those the document asks for: from the start, and again after a jump into the
  second entry.
- Two nightly runs: a normal one, and one with a wrong expectation, which has to fail.
- The guide says how to load and follow a piece, what the limits are, and how it differs from the
  scene chain. Its example is a file that a test loads.
- The evidence says whether version 2 of groove-spec needs changing. The owner lifts the hold there.
