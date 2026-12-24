---
class: gated
---

# How Poly plays groove-spec

Status: current (2026-12-23).

[groove-spec](https://github.com/JimAKennedy/groove-spec) is a language for writing down a
groove's rhythm. This page says which Poly parameter performs each of its ideas. It is for
people changing the engine or the loader.

## What version 1 needs

| In the document | In Poly |
|---|---|
| A lane | One lane, in the order written |
| Its name | The lane's name, cut to the 15 characters the plug-in shows and numbered (`~2`) where two would match. It also [chooses the note](midi-note-mapping.md) |
| Its `pulse` | `cycle.subdivision`: `"1/16"` is 16 |
| Its period, reduced | `cycle.steps` and `fixedPatternLength` |
| Its hits | `fixedPattern`, on a lane with `timeline` on |
| Its accents | `accents`, at full strength. Plain hits play at velocity 80, accented ones at about 108 |

A document with no lanes loads as one lane, switched off.

Every pattern becomes a fixed pattern, whichever operator wrote it. A timeline lane is also
left alone by the macros, so nothing but the document decides when it sounds.

`loadGrooveSpec()` in `engine/include/poly/groove_spec.h` does this. It gives a whole new
groove, or every reason the document was refused. `loadGrooveSpecIntoScene()` puts that groove
in the selected scene and keeps the one it replaced, which `undoGrooveSpec()` puts back. All of
them allocate, so they must never run on the audio thread.

## What Poly declares

`grooveSpecCapabilities()` in `engine/include/poly/groove_spec.h` is the declaration. A
document that needs more is refused, never approximated.

| Limit | Value | Why |
|---|---|---|
| Lanes | 8 | `kMaxLanes` |
| Period | 64 pulses, once reduced | `kMaxSteps` |
| Pulses | 1/1, 1/2, 1/4, 1/8, 1/16 | The values the plug-in's Subdivision parameter keeps. The engine alone could play others, but they would change when a project was saved and loaded |
| Operators | All nine of version 1 | Poly plays the result, not the operator |

A document over 64 KB is refused before it is read, whatever it holds. Reading takes memory in
proportion to the text, and the browser's engine has 16 MB in all.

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
