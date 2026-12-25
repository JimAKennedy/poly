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
- **Four accent levels**, at velocities 110, 90, 80 and 72 over plain hits at 64, whatever the
  document holds. The owner chose them by ear. They replace 108 over 80 for a single accent.
- **Clicking an accent steps** through those four strengths and then off.
- **A piece stops at its end** unless repeat is on.
- **A piece starts at a chosen bar**, bar 1 unless changed.
- **At most 8 passages and 64 entries.** groove-spec's declaration cannot state these.
- **A piece can be exported as MIDI**, whole.
- **The greatest length is 4,096 whole notes**, over two hours at 120 beats a minute.
- **The start stays where it was put.** What is stored is the bar and the length of a bar when it
  was chosen, so a later change of time signature does not move the piece. A host tells a plugin
  the time signature of the moment and not those before it.

Proposed, and confirmed when the milestone that needs each is planned:

- **A separate parameter chooses scenes or piece.** A fourth value of the scene selector
  would turn saved automation for scene B into Morph.
- **Loading a piece chooses it. Loading a groove chooses the scenes** and leaves the piece
  loaded.

## Risks / Trade-offs

- **The audio thread copies all the scenes in every block**, about 38 KB. Eight passages are
  about 150 KB more, so they must stay out of that copy.
- **The browser's engine has its own copy of the chain logic.** A piece's position has to be
  worked out in one place that every host calls.
- **Memory in the browser is fixed at 16 MB.** A piece at the limits takes under 1 MB of it, and
  the work of reading an arrangement is bounded so that no document can take it all.
- **A start chosen in one time signature does not line up in another.** A person who changes the
  project's time signature chooses the bar again.
