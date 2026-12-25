---
class: gated
---

# How Poly plays groove-spec

Status: current (2026-12-24), with groove-spec `v2.1.0`.

[groove-spec](https://github.com/JimAKennedy/groove-spec) is a language for writing down a
groove's rhythm. This page says which Poly parameter performs each of its ideas. It is for
people changing the engine or the loader.

## What a document needs

| In the document | In Poly |
|---|---|
| A lane | One lane, in the order written |
| Its name | The lane's name, cut to the 15 characters the plug-in shows and numbered (`~2`) where two would match. It also [chooses the note](midi-note-mapping.md) |
| Its `pulse` | `cycle.subdivision`: `"1/16"` is 16 |
| Its period, reduced | `cycle.steps` and `fixedPatternLength` |
| Its hits | `fixedPattern`, on a lane with `timeline` on |
| Its accents | `accents`. From version 2 a lane may list several strengths; see [how loud each is](#how-loud-each-accent-is) |
| A meter, from version 2 | Nothing. A meter changes no hit. An accent may name its levels, and then plays as any other accent |

A document with no lanes loads as one lane, switched off.

Every pattern becomes a fixed pattern, whichever operator wrote it. A timeline lane is also
left alone by the macros, so nothing but the document decides when it sounds.

`loadGrooveSpec()` in `engine/include/poly/groove_spec.h` does this. It gives a whole new
groove, or every reason the document was refused. `loadSpecDocument()` takes any document. It puts
a groove in the selected scene and chooses the scenes, or puts a [piece](#pieces) beside them and
chooses that. It keeps what it replaced, and which was chosen, for `undoSpecDocument()` to put back.
All of them allocate, so they must never run on the audio thread.

A document with an arrangement is a [piece](#pieces) and no groove, so `loadGrooveSpec()` refuses it.

### How loud each accent is

The language orders accents and leaves their loudness to the engine. In Poly each level has one
velocity, whatever else the document holds:

| Hit | Velocity |
|---|---|
| Level 1, the strongest | 110 |
| Level 2 | 90 |
| Level 3 | 80 |
| Level 4 | 72 |
| Not accented | 64 |

They were chosen by ear. The loader stores each in `accents` as the strength that raises a hit
from 64 to it. Level 1 needs about 1.22, so `kMaxAccent` allows an accent a little over 1.

## What Poly declares

`grooveSpecCapabilities()` in `engine/include/poly/groove_spec.h` is the declaration. A
document that needs more is refused, never approximated.

| Limit | Value | Why |
|---|---|---|
| Lanes | 8 | `kMaxLanes` |
| Period | 64 pulses, once reduced | `kMaxSteps` |
| Pulses | 1/1, 1/2, 1/4, 1/8, 1/16 | The values the plug-in's Subdivision parameter keeps. The engine alone could play others, but they would change when a project was saved and loaded |
| Operators | All nine | Poly plays the result, not the operator |
| Accent levels | 4 | A lane's accent may be a list, strongest first, from version 2. With more than four, neighbouring levels would be too close to tell apart |
| Arrangements | Yes | From version 2, a document may order passages of given lengths. Poly plays it as a [piece](#pieces), which has limits of its own |

### Pieces

An arrangement becomes a `Piece` (`engine/include/poly/piece.h`): its passages, each an ordinary
groove, and its entries, each with a start and a length in quarter notes. `loadGroovePiece()` makes
one, or gives every reason it cannot. The plug-in and the preview load, play and
[show](ui-guide.md#a-piece) one alike: `tests/fixtures/groove-spec-set.json` holds documents that both
load, and one file says what each must give.

A lane has one place, note and name in every passage, and is switched off in a passage that does not
play it. The limit of 8 lanes counts every lane of the document. A piece has three more limits. A
groove-spec declaration cannot state them, so the loader checks them itself:

| Limit | Value | Refused as |
|---|---|---|
| Passages, used or not | 8 | `too-many-passages` |
| Entries | 64 | `too-many-entries` |
| Length | 4,096 whole notes | `too-long` |

`renderPiece()` gives the notes of one audio block. Each entry is rendered in its own time, so its
patterns start at pulse 0 and are cut off at its end. The result depends on the song position and
on nothing before it. `PiecePlayback` says where the piece starts and whether it repeats:

- **The start** is a bar, with the length of a bar when it was chosen. It does not move when the
  time signature changes later.
- **At its end** a piece stops, or starts again exactly there.

Both stay as they are when another piece is loaded, so that a person can change a file and load it
again. A project keeps the piece, these settings, and whether the piece or the scenes were chosen.

`copyPassage()` makes a passage an ordinary groove in scene A or B, which `undoSpecDocument()` can undo.
`renderPieceToSMF()` in `engine/include/poly/offline_render.h` writes the whole piece once as a MIDI file.
The file has a tempo and no time signatures, as the export of a scene has.

Of the 31 groove-spec cases with an arrangement, 23 render exactly. Three are longer than Poly
plays, and five use a pulse it does not have.

A document over 64 KB is refused before it is read, whatever it holds. Reading takes memory in
proportion to the text, and the browser's engine has 16 MB in all. That holds only because
groove-spec limits a name to 128 characters: until `v2.1.0` it did not, and 32 KB with one very
long name was enough to run the engine out of memory.

The library works out every lane of every passage before it checks these limits, so a small file
could ask for more memory than the browser has. Poly therefore stops it after 2^20 pulses of work,
about 6 MB, when a document has an arrangement or more than 8 lanes. Such a file is refused as
`too-much-work`. One groove of up to 8 lanes keeps the library's own limit, which fits.

## Every concept, including those later versions may add

This table came from section 8 of groove-spec's language design, at commit
[`dec4496`](https://github.com/JimAKennedy/groove-spec/blob/dec44962b38c7c42a67920f4418b22356ebbecd1/docs/language-design.md),
which left it to Poly. ⚠ marks a place where Poly spreads one idea over several parameters,
or uses one name for several ideas.

| Concept | Poly's parameters | Notes |
|---|---|---|
| Pulse length | `cycle.subdivision`, `tempoMultiplier` | A pulse that is not one over a whole number would need `tempoMultiplier` |
| Pattern | `hitCount` with `cycle.steps` and `rotation`, `fixedPattern`, `cellSizes`, `kotekanSourceLane` | ⚠ Four ways to enter a pattern, shown as unrelated features. `kotekanSourceLane` is really a relation between lanes. It follows whatever its source lane plays |
| Displacement | `rotation` in steps, envelope `phaseOffset` as a fraction, `phraseOffset` in beats, `driftRate` in steps per bar | ⚠ One idea, four parameters, four units. A fixed displacement and one that changes over time are different things |
| Density | The `density` macro, each lane's `probability`, the density envelope, the constraints' limits | ⚠ Four levels of one idea |
| Syncopation | The `syncopation` macro, `syncopationOffset` | ⚠ Poly can change it but not measure it |
| Swing and feel | `swingAmount`, `swingMode`, `swingCellSizes`, `subdivisionProfile`, `humanizeMs`, `humanizeMode`, `timingOffsetMs`, `microTimingMs`, the timing envelope | ⚠ The `swing` macro overlaps the per-lane amount |
| Accent and dynamics | `baseVelocity`, `accents`, `emphasisProb`, `ghostFloor`, `velocitySpread`, the velocity and accent envelopes | The loader sets `emphasisProb` and `velocitySpread` to 0. Their defaults would vary some hits at random |
| Phrases and pauses | `phraseLength`, `phraseGap`, `phraseOffset`, `fillPhraseShape` | |
| Change over time | `mutationRate`, `driftRate`, the envelopes, the scene chain | ⚠ Several separate mechanisms |
| Relations between lanes | `kotekanSourceLane` with `kotekanMode` and `kotekanOverlap`; `responseSourceLane` with `responseLeadIn`; `timelineSourceLane` with `timelineStrength` | ⚠ Three separate mechanisms. A response follows its source's phrases, not its hits |
| Anchors | `timeline`, `anchorSteps`, `backbeatProtect` | ⚠ Three unrelated features share the idea |
| Seed | `seed`, `laneSeed`, `seedLocked` | |
