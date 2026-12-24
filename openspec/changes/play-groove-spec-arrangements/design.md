# Design

## Context

Read from Poly's `main` at `9c1d29f` and groove-spec `v2.1.0`. The measurements are in
`docs/plans/groove-spec-v2/vision.md`.

## Goals / Non-Goals

**Goals:** the notes of a piece follow from the song position alone, in the preview, the
plugin and an exported file.

**Non-Goals:** those the vision lists as out of scope, and editing a passage in place.

## Decisions

Confirmed by the owner on 2026-12-24:

- **A passage is played and shown, not edited.** A person who wants to change one copies it
  to a scene. The file stays the original. Editing in place can be added later.
- **A piece is a thing of its own**, beside the scenes and the chain, with its own clock.
  The chain holds two grooves, counts the host's bars, and does not restart a pattern.
- **Four accent levels**, spread evenly down from velocity 108. The owner judges the
  loudness by ear before the numbers are fixed.
- **Clicking an accent steps** through its strengths and then off.
- **A piece stops at its end** unless repeat is on.
- **A piece starts at a chosen bar**, bar 1 unless changed.
- **At most 8 passages and 64 entries.** groove-spec's declaration cannot state these.
- **A piece can be exported as MIDI**, whole.

Proposed, and confirmed when the milestone that needs each is planned:

- **A separate parameter chooses scenes or piece.** A fourth value of the scene selector
  would turn saved automation for scene B into Morph.
- **Loading a piece chooses it. Loading a groove chooses the scenes** and leaves the piece
  loaded.
- **The greatest length is 4,096 whole notes**, over two hours at 120 beats a minute.
- **The strengths of a lane's accents are set by the longest accent list in the document**,
  so level 2 sounds the same in every lane.

## Risks / Trade-offs

- **The audio thread copies all the scenes in every block**, about 38 KB. Eight passages are
  about 150 KB more, so they must stay out of that copy.
- **The browser's engine has its own copy of the chain logic.** A piece's position has to be
  worked out in one place that every host calls.
- **Memory in the browser is fixed at 16 MB.** A piece at the limits is measured in it.
- **A start bar counts the host's bars.** A project that changes time signature has no
  single bar length. The design of M002 settles what is stored.
