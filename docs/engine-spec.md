---
class: gated
---

# Poly Engine — Technical Specification

## Architecture

`poly_engine` is a pure C++ static library with zero VST3 or audio-thread dependencies. The plugin layer (`poly_plugin`) feeds it transport and parameter state, drains its `NoteEvent` output into the host's `IEventList`, and optionally drains an `EmissionEvent` classification stream for the UI desk overlay.

```mermaid
flowchart LR
  subgraph plugin["poly_plugin (VST3)"]
    pc["ProcessContext"]
    params["Parameters"]
    eventlist["IEventList"]
    deskui["(desk UI)"]
  end

  subgraph engine["poly_engine (pure C++)"]
    transport["TransportContext"]
    groove["GrooveState / SceneState"]
    notebuf["NoteEventBuffer"]
    emitbuf["EmissionEventBuffer"]
    render["Engine::renderRange()"]
  end

  pc --> transport
  notebuf --> eventlist
  emitbuf --> deskui
```

The engine must compile and pass its full test suite without the VST3 SDK.

## Core API

```cpp
namespace poly {

class Engine {
public:
    void renderRange(const TransportContext& tc,
                     const GrooveState& state,
                     NoteEventBuffer& out,
                     EmissionEventBuffer* emissions = nullptr);
};

}
```

`renderRange()` is called once per audio process block. It is a **pure function** of its inputs — no internal mutable state, no accumulation between calls. The optional `emissions` sink receives one `EmissionEvent` per step considered, so the desk UI can distinguish base hits, mutation-added notes, mutation-dropped notes, and ghost velocities.

### Real-Time Safety Contract

`renderRange()` must never:
- Allocate heap memory (`new`, `malloc`, `std::vector::push_back` past capacity)
- Acquire locks or mutexes
- Throw exceptions
- Perform I/O (file, network, logging)

All working buffers are stack-allocated or use fixed-capacity `std::array`.

## Timing Model

### PPQ-Derived Positioning

All timing is derived from absolute PPQ (pulses per quarter note) position, never accumulated across blocks:

- **Step PPQ**: `4.0 / cycle.subdivision` — a quarter note is always 1.0 PPQ. Step PPQ is deliberately **meter-independent**: a `steps=7, subdivision=8` lane cycles every 7 × (4/8) = 3.5 PPQ regardless of what the host says the time signature is. This preserves Poly's polymeter contract — lanes speak in their own units.
- **Cycle PPQ**: `stepPpq * cycle.steps` — total PPQ length of one cycle
- **Absolute step index**: `ceil(ppqStart / stepPpq)` to `ceil(ppqEnd / stepPpq)`
- **Cycle-local step**: `absStep % stepsInCycle` (with negative modulo correction)
- **Bar PPQ** (M051 S02): `TransportContext::ppqPerBar()` returns `numerator * (4 / denominator)`. Only three surfaces use it — scene chain boundary detection (`scene.h`), envelope period conversion (`envelope.cpp`), and MIDI capture window (`midi_capture.h`) — because those are user-facing "one bar" counts, not lane math. Defaults to 4.0 (4/4) when the host doesn't publish `kTimeSigValid`.

This guarantees:
- Loop restarts reproduce identically (no drift from accumulated phase)
- Tempo changes take effect immediately (PPQ positions don't change)
- Position jumps produce correct output (no state to invalidate)
- Block boundaries are invisible (same step index regardless of split point)
- Lanes cycle identically under any host meter (only scene chain, envelopes, and capture windows follow host meter)

> **Roadmap note — M034 S02 superseded by M051 S02 (2026-08-16).** The
> meter-independent lane math and the host-meter bar count
> (`TransportContext::ppqPerBar()`) that M034 S02 originally scoped were
> delivered ahead of schedule by **M051 S02** (commit `2af1c77`, decision
> D003, MEM026) — read host time signature, replace the hardcoded bar-length
> constants in `scene.h`, `envelope.cpp`, and `midi_capture.h`, and verify
> chain/envelope/capture behaviour in non-4/4, all proven at the engine level
> by `tests/time_signature_tests.cpp`. M034 S02 was therefore closed as a
> **boundary-verification** slice layered on the M051-delivered engine work:
> it adds the missing VST3-boundary integration proof that a non-4/4 host
> meter flows from `Vst::ProcessContext` (`kTimeSigValid`) through
> `PolyProcessor::process()` into the engine's `TransportContext` and the real
> render call sites (`SceneChainState::update`, `computeEnvelopePhase`, and the
> capture window). No production source change was needed; the slice adds the
> `PolyTestHost` host-time-signature injection capability and the boundary
> regression tests.
> [verified: HostTests.HostTimeSig_ThreeFourReachesEngine]
> [verified: HostTests.HostTimeSig_SevenEightReachesEngineEveryBlock]

### Transport Context

```cpp
struct TransportContext {
    double ppqStart;        // Start of this block in PPQ
    double ppqEnd;          // End of this block in PPQ
    double tempo;           // BPM (for sample-position conversion only)
    double sampleRate;      // Hz
    int32_t blockSize;      // Samples in this block
    bool playing;           // Transport is running
    bool looping;           // Loop mode active
    bool jumped;            // Position discontinuity since last block
    bool wrappedLoop;       // True iff `jumped` is a natural loop wrap
    double loopStartPpq;    // Loop region start
    double loopEndPpq;      // Loop region end
    int16_t timeSigNumerator;    // Host time signature numerator (M051 S02)
    int16_t timeSigDenominator;  // Host time signature denominator (M051 S02)
    // ppqPerBar() → numerator * (4 / denominator). Drives scene chain bar
    // boundaries, envelope periods, and MIDI capture windows. Defaults to 4/4.
};
```

When `playing` is false, `renderRange()` returns immediately with no output. `wrappedLoop` lets callers preserve continuity across natural repeats (capture buffer, scene chain, macro smoother) while still resetting on manual playhead jumps.

## Lane Processing Pipeline

For each active lane in `[0, activeLaneCount)`:

### 1. Pattern Generation (Euclidean)

```cpp
void euclidean(int k, int n, int rotation, std::array<bool, kMaxSteps>& out);
```

Distributes `k` pulses (hits) across `n` steps as evenly as possible using a Bresenham/Bjorklund algorithm. `rotation` shifts the pattern right by that many positions (wrapping).

- `euclidean(4, 16, 0, out)` → standard 4-on-the-floor
- `euclidean(3, 8, 0, out)` → Cuban tresillo `[x . . x . . x .]`
- `euclidean(5, 8, 0, out)` → `[x . x x . x x .]` cinquillo

### Position-weighted stochastic decisions (M002, guide-parity)

Four decisions are rolls against a probability: whether to mutate a step, which
kind of mutation, whether to fill, and whether to activate. A **weight** scales
the probability at the roll site, and `1.0` is a no-op — so a lane with nothing
configured produces the pre-M002 arithmetic unchanged.

```cpp
struct StepWeights { float add, drop, ghost, fill; };  // all 1.0 by default
```

Four named weights rather than one scalar: one number cannot mean attraction
for adds, protection for drops, grammar for ghosts and shape for fills at once.

**Settings live on the lane; weights live in the render context.** `LaneConfig`
carries `timelineSourceLane` and `timelineStrength` — 8 bytes per lane. The
per-step weights are computed into `LaneRenderContext`, which is per-render and
never serialised; storing them on the lane instead would have added about 8 KB
to a `GrooveState` copied three times per block.

The reference lane's onsets resolve once per lane per block, using the same
mutual-reference guard as `kotekanSourceLane`: out of range, self-reference, or
a source pointing back yields no weighting rather than a guess.

**Weights compose multiplicatively**, with an unset source contributing exactly
`1.0`. This differs from the precedence rule M003 applied to subdivision
profiles against `cellSizes`, and deliberately: those were two competing
definitions of one grid, where these are probabilities.

**Weight sources so far.** `timelineSourceLane`/`timelineStrength` feed `add`,
`drop` and `fill` (M002/S01). `ghostGrammar` feeds `ghost`, weighted by distance
to the next accent against distance from the last, and scaled by the Complexity
macro in `macro.cpp` (M002/S02). Accent positions come from the lane's own
`accents` mask, read inside `computeGhostWeight` rather than passed in — an
earlier signature took a pattern parameter and the engine passed the lane's
onsets, which made every step of a fully-lit lane read as accented.

`fillPhraseShape` feeds `fill`, rising through the phrase cycle (M002/S03). It
**redistributes** rather than adds — from `1 - shape` at the cycle's start to
`1 + shape` at its end — because a weight that only ever raised the probability
cannot shift anything once fills saturate. It applies at the fill site rather
than in `laneStepWeights`, since it depends on PPQ position rather than step
index.

`solveTihai` in `poly/tihai.h` is separate from the weighting: pure arithmetic
solving `3P + 2g = remaining`, reporting unsolvable rather than overrunning the
target.

### Response gating (M002/S04)

`responseSourceLane` makes a lane's phrase gate the **complement** of another
lane's, with `responseLeadIn` shifting its view of the call's clock — positive
opens early, negative late. It resolves through the same `referenceLaneUsable`
guard as the timeline reference.

`responseGateOpen` reads the source's **own** phrase gate, never its response
gate. That is what makes a mutual reference harmless: the recursion has nowhere
to go. The guard is belt-and-braces on top of it, and a test pins the property
rather than the guard, because removing the guard fails nothing.

**The thresholds move, never the roll.** `typeRoll`'s bands are cumulative —
drop, then ghost, then add — so scaling the drop edge moves where ghost begins
and the add band absorbs the difference. Weighting the drop edge down therefore
widens the add band, which is the intent: an aligned step is protected from
drops and more available for adds.

### Note sequences (M003, guide-parity)

A lane emits `midiNote` unless it carries a `noteSequence` — up to
`kMaxNoteSequence` (8) entries of `{pitch, durationBeats}`, with
`noteSequenceLength == 0` meaning single-pitched and byte-identical to pre-M003.

| Property | Behaviour |
|---|---|
| index | `sequence[absStep mod length]` — by **position**, not hit ordinal |
| duration | **gate length only**; the step grid still places the onset |
| naming | not `phrase*`, which already means gating rather than content |

Indexing by position is what makes a five-note sequence phase against a
seven-step cycle, keeps the pitch a pure function of absolute PPQ so a locate
reproduces it, and stops a mutation-dropped hit re-voicing everything after it.

Gate-length-only is what keeps pitch orthogonal to placement: durations that
advanced the clock would be a second mechanism for placing onsets beside
`subdivisionProfile` and `cellSizes`.

Serialised at `kNoteSequenceStateVersion` (22), length first and only that many
entries, so an unsequenced lane costs four bytes.

### Swing (M001, guide-parity)

Swing displaces the off-note of each pair late. How far is the lane's
`swingMode`:

| Mode | Displacement | Range |
|---|---|---|
| `Fixed` | `swingAmount * stepDurPpq / 3` | up to exact triplet (2:1) |
| `TempoAdaptive` | derived from `swingRatioAt(tempo, swingAmount)` | up to about 3.5:1 at ballad tempi, narrowing toward straight near 300 BPM |

`Fixed` is the default and is the pre-M001 arithmetic unchanged, so every patch
that predates the mode plays identically. The two agree at a 2:1 ratio: the
adaptive path widens the range rather than introducing a different feel.

The `Swing` VST3 parameter keeps its normalised 0–1 range in both modes — what
changes is what `1.0` means. Widening the mapping unconditionally would have
moved every preset that sets a swing value.

`swingRatioAt` reproduces the *shape* Friberg & Sundström (2002) report; its
coefficients are Poly's own and are commented as such, so refining them against
a source in hand is a data change rather than a code change.

`maxTimingShift` tracks whichever mode is active. A bound left at the fixed
figure while an adaptive lane displaces further drops the onset at a block
boundary — `SwingCurve.SplitRenderingMatchesWholeRenderingWhenAdaptive` fails
when it is.

### Non-isochronous subdivision (M003)

A lane's steps are evenly spaced unless it says otherwise. Two fields change
that, and they answer different questions:

| Field | Question | Type |
|---|---|---|
| `cellCount` / `cellSizes` | how long is each cell? | `int` units |
| `profileCount` / `subdivisionProfile` | how are the units distributed? | `float` ratios |

`computeAdditiveCells()` turns whichever is present into cumulative PPQ
positions, so `prepareLaneContext` has one path for both.

- **Profile only.** The cycle is `profileCount` steps long and the profile is
  normalised to that length: a profile states distribution, never length, so
  scaling every entry changes nothing. Samba's long-short-short-long feel is
  this case — `theory-brazilian` Rule 6, which swing cannot express because
  swing displaces only alternate notes.
- **Cells only.** Today's aksak: integer units per cell, `{2,2,3}` for a
  rachenitsa.
- **Both, same count.** The cells set the length and the profile the
  distribution within it. This is how `theory-balkan` Rule 8's long beat runs
  slightly under 3:2 without shortening the bar.
- **Both, different counts.** The profile cannot be describing those cells, so
  it governs alone.

`swingCellCount` / `swingCellSizes` are a third thing again: a grouping over a
lane's *existing* steps, so swing displaces the final subdivision of each cell
rather than alternate steps across the bar. Unlike `cellCount` they do not
change how many steps the lane has.

All four are state-only, serialised from version 20, and defaulted so that a
lane setting none of them behaves exactly as it did before M003. Per-step
editing in the WebUI is [#305](https://github.com/JimAKennedy/poly/issues/305).

The pattern is recomputed from `LaneConfig` each call — no cached state. Timeline-mode lanes (`timeline=true`) substitute `fixedPattern` for the Euclidean grid, and kotekan-paired lanes substitute the complement of a source lane's pattern.

A lane with `kotekanSourceLane >= 0` derives its pattern from that source lane
instead, and `kotekanMode` selects how:

| Mode | Derivation | Effect |
|------|------------|--------|
| `NyogCag` | `pattern[s] = !src[s]` | the strict complement — the pair never strike together |
| `Telu` | `pattern[s] = !src[s % 3]` | the interlock repeats on a three-pulse cell |
| `Empat` | `pattern[s] = !src[s % 4]` | the interlock repeats on a four-pulse cell |

`src` is the pattern the source lane plays: its `fixedPattern` when it is a
timeline lane, over `fixedPatternLength` steps when that is set and over
`cycle.steps` when it is 0, and its Euclidean pattern otherwise.

The cell modes are then **filled** at any step neither part would strike:
`theory-gamelan` Rule 1 makes gaps in the composite errors, and a periodic
complement of an unrelated Euclidean source does not preserve continuity by
itself. `NyogCag` is already the exact complement and has no gaps to fill.

`kotekanOverlap` then forces the first N structural points — cycle boundary,
phrase join, midpoint — to sound in both parts where the source also strikes, so
the pair's intersection can be non-empty. Both default to the strict complement
with no overlap, which is the pre-M002 behaviour. Only the rhythmic dimension of
*telu* and *empat* is modelled; `theory-gamelan.mdx` discloses that and sources
the pitch dimension.

### 2. Step Iteration

For each absolute step index in the block's PPQ range:

1. Compute PPQ position: `absStep * stepPpq`
2. Guard: position must be within `[ppqStart, ppqEnd)`
3. Map to cycle-local step: `absStep % stepsInCycle` (handles negative values; wraps at `fixedPatternLength` in timeline mode, `cellCount` in additive-cell mode)
4. Check pattern at that step position

### 3. Classification (mutation, activation, probability, fill)

Each on-pattern step is classified via `classifyStep()` into one of five outcomes:

| Outcome | Meaning |
|---------|---------|
| `Base` | Emitted, on-pattern, unmodified velocity |
| `Ghost` | Emitted, on-pattern, mutation floored to ghost velocity |
| `Add` | Emitted, off-pattern (mutation-added or fill-added) |
| `Drop` | Suppressed, on-pattern (mutation drop, probability cull, activation cull) |
| `Silent` | Off-pattern non-hit — not recorded (nothing to display) |

Anchor steps (`ConstraintConfig::anchorSteps`) bypass mutation/probability so protected positions always fire.

#### Constraint resolution (`resolveConstraints`)

After macros are resolved, `resolveConstraints()` applies each lane's
`ConstraintConfig` to the macro-resolved state:

- **Density bounds** — `hitCount` is clamped to `[densityMin, densityMax]`
  (within the lane's step count), and a global `globalDensityCeiling` scales
  all lanes' hit counts down proportionally (never below each lane's
  `densityMin`, or 1) when their sum exceeds the ceiling.
- **Backbeat protection** — for a lane whose `ConstraintConfig::backbeatProtect`
  is set, `resolveConstraints` restores the lane's **original authored**
  `emphasisProb`, `baseVelocity`, and `rotation` (overwriting the
  macro-resolved values). This keeps an authored backbeat on its intended
  downbeat placement even under maximum syncopation: the `syncopation` macro
  would otherwise rotate the lane's Euclidean pattern off beats 2 and 4.
  Factory presets activate this on every non-timeline `Backbeat`-role lane
  (`presets.cpp` `protectBackbeatLanes`); the timeline-locked referent lane is
  macro-immune and never carries the Backbeat role, so it is left untouched.
  [verified: PresetConformance.BackbeatSurvivesSyncopationRotation]
  [verified: PresetConformance.BackbeatSurvivesSyncopationDefault]

### 4. Velocity Computation

```cpp
float velBase = baseVelocity / 127.0f;
float velRand = deterministicRand(seed, laneId, absStep, /*channel=*/1);
float spread = velocitySpread * (velRand * 2.0f - 1.0f);  // bipolar
float vel = clamp(velBase + spread + envelope + accent, 0.0f, 1.0f);
```

An accented step is raised by its accent's strength times `kAccentVelocityBoost` (0.6) of the room left above it, on every pass; `emphasisProb` can then add a further nudge. A strength is 0 to `kMaxAccent` (1.25), and `sanitizeGrooveState` holds it there. The editor's four strengths and a groove spec's four accent levels are the same values, up to about 1.22, which raises a hit from velocity 64 to 110. Envelope evaluation contributes to velocity, density, probability, note length, timing, activation, and fill likelihood — see the `EnvTarget` enum below.

### 5. Event Output

```cpp
struct NoteEvent {
    double ppqPosition;   // absolute PPQ
    int16_t pitch;        // MIDI note (post-NoteMap remap for plugin path)
    float velocity;       // 0.0–1.0 normalized
    double duration;      // PPQ
    int16_t channel;      // MIDI channel (0-15, or lane index if auto)
    int16_t laneIndex;    // originating lane
};
```

Events are pushed to the fixed-capacity `NoteEventBuffer` (256 events per block; overflow bumps `droppedCount`).

## Emission Classification Stream

Optional per-step classification for the desk UI. Populated when `renderRange()` is called with a non-null `emissions` sink:

```cpp
enum class EmissionKind : uint8_t { Base, Ghost, Add, Drop };

struct EmissionEvent {
    double ppqPosition;         // grid step position
    double shiftedPpqPosition;  // post-timing-shift audible onset (== ppqPosition for Drop)
    int16_t cycleStep;
    int16_t laneIndex;
    uint8_t kind;    // EmissionKind
};
```

`ppqPosition` is the grid step; `shiftedPpqPosition` is where the note actually sounds after swing, syncopation, per-step micro-timing, humanize, and the lane timing offset are applied — so the desk "played" timeline can place a syncopated/delayed hit where it is heard, not where its grid step sits. A `Drop` never schedules a note, so its `shiftedPpqPosition` equals `ppqPosition`. `Silent` outcomes are omitted (nothing to render). The buffer holds up to `kMaxEmissionsPerBlock=512` entries per block; overflow bumps `droppedCount` and is safe.

## Deterministic RNG

```cpp
float deterministicRand(uint64_t seed, int laneId, int64_t absStep, uint32_t channel);
```

Position-seeded hash using splitmix64 mixing. The four input dimensions ensure:

- **seed**: Global patch seed for reproducibility
- **laneId**: Lane isolation — changing one lane doesn't affect others (see also `sanitizeGrooveState`, which enforces `id == laneIndex` so hostile presets can't correlate lanes)
- **absStep**: Position in musical time — same step always gets same roll
- **channel**: Purpose isolation — each decision stream is statistically independent

### Channel Assignment

| Channel | Purpose |
|---------|---------|
| 0 | Probability gate |
| 1 | Velocity spread |
| 2 | Accent emphasis gate |
| 3 | Humanize timing jitter |
| 4 | Fill likelihood |
| 5 | Activation weight |
| 8 | Mutation-fire gate (per-cycle-step) |
| 9 | Mutation type (drop / ghost / add) |

Returns `[0.0, 1.0)`. The hash combines all inputs via XOR with golden-ratio-derived constants, then applies three rounds of splitmix64 mixing.

## Data Model

### GrooveState (Serializable Patch)

```cpp
struct GrooveState {
    std::array<LaneConfig, kMaxLanes> lanes;
    int activeLaneCount;                            // 4–8
    std::array<Envelope, kMaxGlobalEnvelopes> globalEnvelopes;
    int globalEnvelopeCount;
    MacroValues macros;
    uint64_t seed;
    int globalDensityCeiling;                       // 0 = disabled
};
```

### SceneState (What the Plugin Actually Serializes)

```cpp
struct SceneState {
    GrooveState sceneA;
    GrooveState sceneB;
    SceneSelect select;         // A | B | Morph
    float morphAmount;          // 0.0–1.0 (A↔B blend when Morph)
    NoteMap noteMap;            // 128-entry post-render pitch remap
    SceneChainConfig chain;     // ordered scene playback
    PieceSettings piece;        // is a piece chosen, where it starts, does it repeat
};
```

Under `SceneSelect::Morph`, the render path materializes an interpolated `GrooveState` from A and B via `interpolateGrooveState()` — the `MorphAmount` parameter controls the blend.

### LaneConfig

<!-- BEGIN GENERATED: laneconfig -->
| Field | Type | Default | Description |
|-------|------|---------|-------------|
| id | int | 0 | Lane identifier (used in RNG keying) |
| role | Role | Custom | Semantic role for UI grouping |
| midiNote | int16 | 36 | MIDI pitch (drum map) |
| cycle | Cycle | Steps × Subdivision defaults | Cycle length and subdivision |
| hitCount | int | 4 | Euclidean pulse count |
| rotation | int | 0 | Pattern rotation offset |
| probability | float | 100% | Per-step trigger probability |
| baseVelocity | uint8 | 100 | Nominal velocity (0–127) |
| accents | AccentMask | all 0 | Accent strength of each step, 0 to 1.25 |
| emphasisProb | float | 50% | Accent expression probability |
| ghostFloor | uint8 | 30 | Minimum ghost-note velocity |
| velocitySpread | float | 5% | Velocity randomization range |
| humanizeMs | float | 0 | Timing jitter in milliseconds |
| active | bool | On | Lane on/off |
| envelopes | EnvelopeAssign[4] | — | Per-lane envelope assignments |
| envelopeCount | int | 0 | Active envelope count |
<!-- END GENERATED: laneconfig -->

The table above is generated from `engine/include/poly/types.h` by `scripts/generate-param-docs.mjs` (M048 S05). Do not hand-edit — CI's `jk-standards` generated-freshness check rejects any divergence. Additional `LaneConfig` fields not yet exposed via the generator: `midiChannel`, `swingAmount`, `noteDuration`, `phraseLength`/`phraseGap`/`phraseOffset`, `mutationRate`, `driftRate`, `timingOffsetMs`, `syncopationOffset`, `tempoMultiplier`, `kotekanSourceLane`, `cellCount`/`cellSizes`, `profileCount`/`subdivisionProfile`, `swingCellCount`/`swingCellSizes`, `swingMode`, `humanizeMode`, `timelineSourceLane`/`timelineStrength`, `noteSequence`/`noteSequenceLength`, `timeline`/`fixedPattern`/`fixedPatternLength`, `microTimingMs`, `constraints`.

### MacroValues (Six Musical-Intent Controls)

```cpp
struct MacroValues {
    float complexity;   // adds Euclidean rotation + envelope depth
    float density;      // scales probability + hitCount
    float syncopation;  // pushes even steps late
    float swing;        // per-lane swing amount
    float tension;      // envelope depth scaling
    float humanize;     // timing looseness
};
```

Applied via `resolveMacros(GrooveState) → GrooveState` in `engine/src/macro.cpp` before the lane render loop. Called from both the plugin processor and the WASM host so preset macros affect audible output.

### NoteMap (Global Pitch Remap)

```cpp
struct NoteMap {
    std::array<int16_t, 128> map;   // identity by default
    int16_t apply(int16_t note) const;
    void reset();
};
```

Applied by the plugin layer between engine output and MIDI emission. Lets a preset re-slot its lanes onto the user's actual drum kit without changing lane configuration.

### SceneChain

```cpp
struct SceneChainConfig {
    std::array<SceneChainEntry, kMaxChainEntries> entries;
    int entryCount;
    ChainMode mode;             // OneShot | Loop | PingPong
    bool enabled;
};
```

`SceneChainState::update(config, ppqPosition)` returns the current `SceneSelect` for a given PPQ, advancing at bar boundaries. Used by both the plugin processor and the WASM host so chain playback matches between DAW and site.

### Piece

A groove-spec arrangement in memory: up to 8 `GrooveState` passages and up to 64 entries, each with
a start and a length in quarter notes. It is separate from `SceneState`, which the plug-in copies in
every block and which holds only the piece's settings. From version 23, `writeSceneState()` and
`readSceneState()` take a piece as well and keep it after the scenes. The starts are not saved: they
follow from the lengths. A damaged piece is dropped, and the scenes still load.

When a piece is loaded and chosen, both hosts call `renderPiece()` in place of the scenes. The scene
chain, morph, macros, seed and Fill Now have no effect on it. The note map and MIDI capture do.

`renderPiece(tc, piece, playback, out)` is a pure function of its arguments. For each entry that the
block touches it calls `Engine::renderRange()` in the entry's own time, then keeps the notes whose
song position lies in the block. It allocates nothing and is safe on the audio thread. See
[How Poly plays groove-spec](groove-spec-parameters.md#pieces).

`piecePositionAt(piece, playback, songPpq)` says which entry a song position is in, how far into it,
and how often the piece has started again. It uses the arithmetic of `renderPiece()`, and a test holds
every note to it. `pieceToJson()` and `piecePositionToJson()` (`poly/piece_json.h`) put the piece and
the position into words for the page. Both hosts use them, so a piece looks the same in both.

`copyPassage()` (`poly/groove_spec.h`) puts a passage in a scene, where it is a groove like any other.
`renderPieceToSMF()` (`poly/offline_render.h`) writes a piece as a MIDI file through `renderPiece()`. It
starts at the first entry, is not held to `kMaxRenderBars`, and ends where the piece ends.

## Enum Reference

### Role (Lane Semantics)

`AnchorPulse`, `Backbeat`, `Shimmer`, `Accent`, `Ghost`, `Ornament`, `Fill`, `Custom`. Used for UI grouping and preset organization — not a functional gate on the render path.

### EnvTarget (Envelope Destinations)

`Velocity`, `Density`, `Probability`, `AccentBias`, `NoteLength`, `TimingLooseness`, `ActivationWeight`, `FillLikelihood`.

### Shape (Envelope Curves)

`Ramp`, `Sine`, `Triangle`, `Curve`, `StepList` (up to `kMaxStepListEntries=16` values).

### SceneSelect / ChainMode

`SceneSelect`: `A`, `B`, `Morph`. `ChainMode`: `OneShot`, `Loop`, `PingPong`.

## Capacity Constants

| Constant | Value | Rationale |
|----------|-------|-----------|
| kMaxLanes | 8 | UI complexity ceiling |
| kMaxSteps | 64 | Supports up to 64-step cycles |
| kMaxEnvelopesPerLane | 4 | Multi-timescale without overload |
| kMaxGlobalEnvelopes | 8 | Global modulation slots |
| kMaxStepListEntries | 16 | StepList envelope resolution |
| kMaxEventsPerBlock | 256 | Bounded note-output buffer |
| kMaxEmissionsPerBlock | 512 | Bounded classification stream (each step may emit) |
| kMaxChainEntries | 16 | Bounded scene chain length |
| kMaxPassages | 8 | A piece is about 150 KB at this size |
| kMaxPieceEntries | 64 | Bounded piece, one block of fixed size |
| kMaxPieceWholeNotes | 4096 | Over two hours at 120 BPM |

## Related Subsystems

Behaviors described in the data model above are implemented across the engine's
supporting modules — refer to those sources for evaluation semantics:

- **Accent expression** (`AccentMask`, `emphasisProb`) — evaluated in
  `engine/src/engine.cpp` via `effectiveEmphasis` gating against
  `deterministicRand` channel 2.
- **Envelope evaluation** (`EnvelopeAssign`, per-lane and global) —
  `engine/src/envelope.cpp:computeEnvelopePhase` derives phase from absolute
  PPQ; shape functions in the same file map phase to modulation value.
- **Humanization** (`humanizeMs`) — applied in `engine/src/engine.cpp` as a
  ms-to-PPQ timing offset seeded by `deterministicRand` channel 3.
- **Macro resolution** (`MacroValues`) — `engine/src/macro.cpp:resolveMacros`
  maps macros to per-lane parameter deltas before the lane render loop; called
  from both the plugin processor and the WASM host.
- **Scene morph / chain** — `engine/src/scene.cpp:interpolateGrooveState` +
  `SceneChainState::update`; the plugin's `PolyProcessor::process` chooses A,
  B, or a morph blend per block based on `SceneSelect` and optional chain state.
- **State I/O** — `engine/include/poly/state_io.h` versions preset serialization
  at `kCurrentStateVersion=23` (v23 adds the piece and its settings; v16
  migrates pre-Bjorklund lane rotations — see `euclideanMigrationDelta`);
  `sanitizeGrooveState` enforces engine-safe
  ranges on every deserialize so a corrupted preset can never index past a
  fixed-size array or produce a zero-length cycle. Every serialised float is
  clamped to a finite range, not only its count: one non-finite
  `subdivisionProfile` entry once made a cycle length NaN, which reached an
  envelope phase and indexed `stepValues` at `INT_MIN` (nightly libFuzzer,
  2026-10-11).
