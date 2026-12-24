// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2024-2026 Jim Kennedy
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace poly {

// --- Constants ---

static constexpr int kMaxLanes = 8;
static constexpr int kMaxSteps = 64;
static constexpr int kMaxEnvelopesPerLane = 4;
static constexpr int kMaxGlobalEnvelopes = 8;
static constexpr size_t kMaxEventsPerBlock = 256;

// --- Transport ---

// region:transport-context
struct TransportContext {
    double ppqStart = 0.0;
    double ppqEnd = 0.0;
    double tempo = 120.0;
    double sampleRate = 44100.0;
    int32_t blockSize = 512;
    bool playing = false;
    bool looping = false;
    bool jumped = false;
    // M046 S06 P9: true when this block is the first block after a natural loop
    // wrap (playhead snapped from ~loopEndPpq back to ~loopStartPpq while
    // looping). Callers that clear per-jump state (capture buffer, scene chain,
    // macro smoother) should gate on !wrappedLoop to preserve continuity across
    // repeats. Pending note-offs still flush unconditionally to avoid stuck notes.
    bool wrappedLoop = false;
    double loopStartPpq = 0.0;
    double loopEndPpq = 0.0;
    // M051 S02 E6: host time signature drives bar-unit math where "bar" is a
    // user-facing count — scene chain "advance every N bars," envelope
    // `periodBars`, MIDI capture "last N bars." Lane cycles remain
    // meter-independent: a steps=7/subdivision=8 lane always cycles every 7/8,
    // regardless of host meter (subdivision is notes-per-bar, and 4.0 PPQ stays
    // the reference bar for step math). Plugin populates from
    // Vst::ProcessContext::timeSigNumerator/Denominator under kTimeSigValid;
    // defaults to 4/4 for engine tests and hosts that don't publish it.
    int16_t timeSigNumerator = 4;
    int16_t timeSigDenominator = 4;

    // PPQ per bar = numerator * (4 / denominator). Poly's PPQ unit is one
    // quarter note, so a 7/8 bar is 7 * (4/8) = 3.5 PPQ.
    double ppqPerBar() const {
        return static_cast<double>(timeSigNumerator) * (4.0 / static_cast<double>(timeSigDenominator));
    }
};
// endregion:transport-context

// --- Note Output ---

// region:note-event
struct NoteEvent {
    double ppqPosition = 0.0;
    int16_t pitch = 0;
    float velocity = 0.0f;
    double duration = 0.0;
    int16_t channel = 0;
    int16_t laneIndex = 0;
};
// endregion:note-event

struct NoteEventBuffer {
    std::array<NoteEvent, kMaxEventsPerBlock> events{};
    size_t count = 0;
    size_t droppedCount = 0;

    void clear() {
        count = 0;
        droppedCount = 0;
    }

    bool push(const NoteEvent& e) {
        if (count >= kMaxEventsPerBlock) {
            ++droppedCount;
            return false;
        }
        events[count++] = e;
        return true;
    }
};

// --- Emission Classification (M045 S01 T01) ---
//
// The desk grid historically displayed the base Euclidean pattern only, so
// mutation-added, mutation-dropped, ghost-velocity, and probability-culled
// hits were invisible — the observed "Jazz Bop Ride snare is all over the
// place" bug. renderRange optionally emits one EmissionEvent per considered
// step so the UI can composite the truth on top of the base pattern.
// Base:  emitted, on-pattern, unmodified velocity
// Ghost: emitted, on-pattern, mutation floored velocity
// Add:   emitted, off-pattern position (mutation-added or fill-added)
// Drop:  NOT emitted, on-pattern (mutation drop or probability/activation cull)
// Silent (off-pattern non-hit) is not recorded — nothing to display.
// M002 S01 (EC06). The interlock style a kotekan pair uses. Defined by what the
// engine computes, not by appeal to the tradition: `src` is the source lane's
// resolved pattern, and the derived part is
//   NyogCag  pattern[s] = !src[s]        -- the strict complement
//   Telu     pattern[s] = !src[s % 3]    -- repeats on a three-pulse cell
//   Empat    pattern[s] = !src[s % 4]    -- repeats on a four-pulse cell
// The cell modes are then filled wherever neither part would strike, because
// theory-gamelan Rule 1 makes gaps in the composite errors and a periodic
// complement of an unrelated source does not preserve continuity on its own.
// Only the rhythmic dimension of telu and empat is modelled; the terms also
// carry pitch meaning, which theory-gamelan.mdx discloses and sources.
enum class KotekanMode : uint8_t {
    NyogCag = 0,
    Telu = 1,
    Empat = 2,
};

enum class EmissionKind : uint8_t {
    Base = 0,
    Ghost = 1,
    Add = 2,
    Drop = 3,
};

struct EmissionEvent {
    double ppqPosition = 0.0;
    // Post-timing-shift onset (swing, syncopation, per-step micro-timing,
    // humanize, and the lane timing offset applied) — the ppq the audible note
    // actually fires at. Equals ppqPosition for Drop emissions, which never
    // schedule a note and so have no shifted onset. Consumed by the desk
    // "played" timeline so a syncopated/delayed hit is shown where it sounds,
    // not where its grid step sits.
    double shiftedPpqPosition = 0.0;
    int16_t cycleStep = 0;
    int16_t laneIndex = 0;
    uint8_t kind = 0; // EmissionKind
};

static constexpr size_t kMaxEmissionsPerBlock = 512;

struct EmissionEventBuffer {
    std::array<EmissionEvent, kMaxEmissionsPerBlock> events{};
    size_t count = 0;
    size_t droppedCount = 0;

    void clear() {
        count = 0;
        droppedCount = 0;
    }

    bool push(const EmissionEvent& e) {
        if (count >= kMaxEmissionsPerBlock) {
            ++droppedCount;
            return false;
        }
        events[count++] = e;
        return true;
    }
};

// --- Lane Model ---

enum class Role : uint8_t { AnchorPulse, Backbeat, Shimmer, Accent, Ghost, Ornament, Fill, Custom };

struct Cycle {
    int steps = 4;
    int subdivision = 4; // 1=whole, 2=half, 4=quarter, 8=eighth, 16=sixteenth
};

// M073 S02: Explicit per-step accents apply this deterministic proportional-headroom
// boost (accentVal * boost * remaining-headroom) unconditionally — decoupled from the
// emphasisProb roll. The headroom factor keeps a mid-velocity lane strictly below 1.0
// (never saturates) while staying proportional to the graduated accent value.
inline constexpr float kAccentVelocityBoost = 0.6f;

// The strongest accent a step may have. A person sets accents up to 1. A groove spec goes
// further, because its plain hits are quiet and its strongest accent is loud.
inline constexpr float kMaxAccent = 1.25f;

struct AccentMask {
    std::array<float, kMaxSteps> steps{};
};

// --- Envelopes ---

enum class EnvTarget : uint8_t {
    Velocity,
    Density,
    Probability,
    AccentBias,
    NoteLength,
    TimingLooseness,
    ActivationWeight,
    FillLikelihood
};

enum class Shape : uint8_t { Ramp, Sine, Triangle, Curve, StepList };

static constexpr int kMaxStepListEntries = 16;

struct Envelope {
    EnvTarget target = EnvTarget::Velocity;
    float periodBars = 4.0f;
    Shape shape = Shape::Sine;
    float depth = 1.0f;
    float phaseOffset = 0.0f;
    float curvature = 0.0f;
    std::array<float, kMaxStepListEntries> stepValues{};
    int stepCount = 0;
};

struct EnvelopeAssign {
    Envelope envelope{};
    bool active = true;
};

// --- Constraints ---

struct ConstraintConfig {
    AccentMask anchorSteps{};
    bool backbeatProtect = false;
    int densityMin = 0;
    int densityMax = kMaxSteps;
};

// M001 S01 (GP01). How swing's amount maps to displacement.
//
// Fixed is the pre-M001 mapping exactly: swingAmount * stepDurPpq / 3, capped
// at exact triplet and invariant with tempo. TempoAdaptive derives the ratio
// from the host tempo, which is what 12-jazz.mdx already teaches swing does and
// what the engine could not express.
enum class SwingMode : uint8_t { Fixed = 0, TempoAdaptive = 1 };

// M001 S02 (GP02). Where humanize's displacement comes from.
//
// WhiteNoise is the pre-M001 draw exactly: one independent seeded value per
// step. Correlated sums octaves of value noise over the absolute step index, so
// a lane drifts rather than jittering -- the fluctuation shape Hennig et al.
// (2011) measure in human performance.
enum class HumanizeMode : uint8_t { WhiteNoise = 0, Correlated = 1 };

// M003 S01 (GP07). A lane's optional note sequence.
//
// Eight entries, per #245's own proposal: a separate, smaller bound than
// kMaxSteps keeps the per-lane cost to a few dozen bytes, and spending 64
// entries a lane on a field most lanes will not use is the trade M002 declined
// when it kept per-step weights out of LaneConfig.
//
// Named `noteSequence` rather than anything with `phrase` in it: phraseLength,
// phraseGap and phraseOffset already mean GATING, not content, and #245 flags
// the collision explicitly.
static constexpr int kMaxNoteSequence = 8;

struct NoteSequenceEntry {
    int16_t pitch = 60;
    // Gate length in beats. 0 = use the lane's noteDuration. This never moves
    // the NEXT note: the step grid decides when notes start, so a sequence does
    // not become a second mechanism for placing onsets beside
    // subdivisionProfile and cellSizes. See M003-decisions.md.
    float durationBeats = 0.0f;
};

// --- Lane Config ---

// region:lane-config
struct LaneConfig {
    int id = 0;
    Role role = Role::Custom;
    int16_t midiNote = 36;
    // M003 S01 (GP07). noteSequenceLength == 0 leaves the lane single-pitched
    // on midiNote above, byte-identically to pre-M003.
    std::array<NoteSequenceEntry, kMaxNoteSequence> noteSequence{};
    int noteSequenceLength = 0;
    int16_t midiChannel = -1; // -1 = auto (lane index); 0-15 = explicit MIDI channel
    Cycle cycle{};
    int hitCount = 4;
    int rotation = 0;
    float probability = 1.0f;
    uint8_t baseVelocity = 100;
    AccentMask accents{};
    float emphasisProb = 0.5f;
    uint8_t ghostFloor = 30;
    float velocitySpread = 0.05f;
    float humanizeMs = 0.0f;
    // M001 S02 (GP02). State-only, and carried in the same kStateVersion bump
    // as swingMode -- one version for the milestone, not one per slice.
    HumanizeMode humanizeMode = HumanizeMode::WhiteNoise;
    float swingAmount = 0.0f;
    // M001 S01 (GP01). State-only, like kotekanMode: the per-lane expression
    // parameter family is full at kParamsPerLane == 16 and the core family is
    // at 14, and a feel-mode is a style choice rather than automation material.
    // Fixed is the default, so every pre-M001 patch is byte-identical.
    SwingMode swingMode = SwingMode::Fixed;
    float noteDuration = 0.0f;
    float phraseLength = 0.0f;      // beats; 0 = continuous (no phrase gating)
    float phraseGap = 0.0f;         // beats; silence between phrases
    float phraseOffset = 0.0f;      // beats; phase offset for this lane's phrase cycle
    float mutationRate = 0.0f;      // 0.0-1.0; per-step mutation probability each cycle
    float driftRate = 0.0f;         // steps per bar; pattern rotation rate from absolute PPQ
    float timingOffsetMs = 0.0f;    // ms; positive = late, negative = early; range [-20, +20]
    float syncopationOffset = 0.0f; // 0.0-1.0; pushes even (strong-beat) steps late
    float tempoMultiplier = 1.0f;   // 0.25-4.0; per-lane tempo scaling (Nancarrow-style)
    int kotekanSourceLane = -1;     // -1=independent, 0-7=complement of source lane's pattern
    // M002 S01 (GP03). The timeline this lane weights its stochastic decisions
    // against -- typically the clave or bell lane. -1 = none, which leaves every
    // weight at exactly 1.0 and the arithmetic byte-identical to pre-M002.
    // Strength is signed: positive attracts adds toward the timeline's onsets
    // and protects them from drops, negative does the reverse.
    int timelineSourceLane = -1;
    float timelineStrength = 0.0f;
    // M002 S02 (GP04). How strongly ghosts favour the approach to an accent.
    // 0 = the flat per-step roll this repo shipped before M002. Scaled by the
    // Complexity macro in macro.cpp, so low Complexity keeps grooves clean.
    float ghostGrammar = 0.0f;
    // M002 S03 (GP05). How sharply fills concentrate toward the end of the
    // phrase cycle. 0 = the position-blind roll this repo shipped before M002.
    float fillPhraseShape = 0.0f;
    // M002 S04 (GP06). The lane this one answers. -1 = independent, which
    // leaves the gate exactly as it was before M002. Lead-in is in beats:
    // positive opens the response early (anticipating the call's end),
    // negative opens it late (dovetailing past it).
    int responseSourceLane = -1;
    float responseLeadIn = 0.0f;
    // M002 S01 (EC06). The interlock style, and how many structural points the
    // pair strikes together. Both are state-only: the per-lane VST3 parameter
    // family is full (kParamsPerLane == 16, kKotekanSource occupies slot 15),
    // and a style choice does not want an automation lane. Defaults reproduce
    // the pre-M002 strict complement exactly.
    KotekanMode kotekanMode = KotekanMode::NyogCag;
    int kotekanOverlap = 0;                 // structural steps struck by both parts; 0 = strict
    int fillEveryNBars = 0;                 // 0 = no bar-gated fill; N>0 = play off-pattern fill on bars whose
                                            // absolute bar index is a multiple of N (deterministic, PPQ-derived)
    int cellCount = 0;                      // 0 = equal cells (standard Euclidean); >0 = additive/aksak
    std::array<int, kMaxSteps> cellSizes{}; // subdivision units per cell; sum = total cycle length
    // M003 S01 (EC08). Non-isochronous subdivision: each entry is a step's
    // duration as a multiple of the base step. profileCount == 0 takes the
    // existing branch untouched, so every pre-M003 patch is byte-identical.
    // The profile is normalised so the cycle keeps the length it would have had
    // evenly -- it states distribution, never length -- and takes precedence
    // over cellSizes, which are structure rather than feel.
    std::array<float, kMaxSteps> subdivisionProfile{};
    int profileCount = 0;
    // M003 S02 (EC09). A grouping over the lane's existing steps, for feel.
    // Distinct from cellCount/cellSizes, which replace the steps with one per
    // cell: a lane with swingCellSizes {2,2,3} still has seven steps, and swing
    // displaces within each cell rather than across the bar. 0 = no grouping,
    // which leaves every swung lane keying off (cycleStep % 2) as before.
    int swingCellCount = 0;
    std::array<int, kMaxSteps> swingCellSizes{};
    bool timeline = false;                      // timeline mode: use fixedPattern, immune to macros
    std::array<bool, kMaxSteps> fixedPattern{}; // per-step on/off for timeline mode
    // timeline mode pattern length: 0 = use cycle.steps; >0 = explicit length that governs both editable slot count
    // AND playback cycle wrap (see prepareLaneContext in engine.cpp; enforced M049 S02 / E2 fix).
    int fixedPatternLength = 0;
    std::array<float, kMaxSteps> microTimingMs{}; // per-step timing offset in ms; range [-20, +20]
    // M034 S03: per-lane seed lock. laneSeed is the preserved RNG seed a locked
    // lane derives from; seedLocked pins it so a global reroll (GrooveState::seed
    // change) leaves this lane's output byte-identical while other lanes re-roll.
    // The WebUI captures the current global seed into laneSeed when the user locks
    // the lane. Defaults (seedLocked=false, laneSeed=0) make laneEffectiveSeed
    // return the global seed unchanged, so pre-change output is byte-identical.
    uint64_t laneSeed = 0;
    bool seedLocked = false;
    bool active = true;
    std::array<EnvelopeAssign, kMaxEnvelopesPerLane> envelopes{};
    int envelopeCount = 0;
    ConstraintConfig constraints{};
};
// endregion:lane-config

// Effective RNG seed for a lane. A locked lane (seedLocked=true) derives every
// deterministicRand roll from its preserved laneSeed, so its output stays
// byte-identical across a global reroll; an unlocked lane uses the global seed.
// With the defaults (seedLocked=false) this returns globalSeed unchanged, so
// output is byte-identical to the pre-lock RNG path (determinism tests stay
// green). laneId is still XOR-mixed inside deterministicRand, so two locked
// lanes sharing a laneSeed still diverge by lane index.
inline uint64_t laneEffectiveSeed(const LaneConfig& cfg, uint64_t globalSeed) {
    return cfg.seedLocked ? cfg.laneSeed : globalSeed;
}

// --- Additive cell helpers ---

struct AdditiveCellInfo {
    std::array<double, kMaxSteps> cumPpq{};
    double totalPpq = 0.0;
    int count = 0;
};

inline AdditiveCellInfo computeAdditiveCells(const LaneConfig& cfg) {
    AdditiveCellInfo info{};
    double basePpq = 4.0 / cfg.cycle.subdivision;

    // M003 S01 (EC08). A subdivision profile wins over integer cells: both
    // reaching here needs a stated winner, and combining two non-isochronies
    // silently is what nobody can reason about later.
    if (cfg.profileCount > 0) {
        int count = cfg.profileCount < kMaxSteps ? cfg.profileCount : kMaxSteps;
        double sum = 0.0;
        for (int i = 0; i < count; ++i)
            sum += static_cast<double>(cfg.subdivisionProfile[static_cast<size_t>(i)]);
        // A profile summing to nothing is not a feel, and dividing by it would
        // put infinities into the timing path.
        if (sum <= 0.0)
            return info;
        // M003 S02: cells set length, the profile sets distribution. A lane
        // declaring the same number of cells as profile entries keeps the cycle
        // length its cells imply, and the profile supplies the proportions
        // within it -- which is how an aksak long beat is compressed below 3:2
        // without shortening the bar. When the counts disagree the profile
        // cannot be describing those cells, so it governs alone and the cycle
        // is profileCount steps long, as for any non-additive lane.
        double targetUnits = static_cast<double>(count);
        if (cfg.cellCount == count) {
            int cellTotal = 0;
            bool cellsUsable = true;
            for (int i = 0; i < count; ++i) {
                if (cfg.cellSizes[static_cast<size_t>(i)] <= 0) {
                    cellsUsable = false;
                    break;
                }
                cellTotal += cfg.cellSizes[static_cast<size_t>(i)];
            }
            if (cellsUsable && cellTotal > 0)
                targetUnits = static_cast<double>(cellTotal);
        }
        double scale = sum / targetUnits;
        info.count = count;
        double accum = 0.0;
        for (int i = 0; i < count; ++i) {
            info.cumPpq[static_cast<size_t>(i)] = accum;
            accum += (static_cast<double>(cfg.subdivisionProfile[static_cast<size_t>(i)]) / scale) * basePpq;
        }
        info.totalPpq = accum;
        return info;
    }

    if (cfg.cellCount <= 0)
        return info;
    info.count = cfg.cellCount;
    double accum = 0.0;
    for (int i = 0; i < cfg.cellCount && i < kMaxSteps; ++i) {
        info.cumPpq[static_cast<size_t>(i)] = accum;
        accum += static_cast<double>(cfg.cellSizes[static_cast<size_t>(i)]) * basePpq;
    }
    info.totalPpq = accum;
    return info;
}

// --- Note sequence (M003 S01, GP07) ---

// The pitch this lane emits at an absolute step position.
//
// Indexed by POSITION, not by hit ordinal. A five-note sequence over a
// seven-step cycle therefore phases -- the device #245 asks for -- while
// remaining a pure function of absolute step, so a locate reproduces it and a
// mutation dropping a hit does not re-voice everything after it. Indexing by
// hit ordinal would make the melody a function of the mutation rolls.
inline int16_t noteSequencePitch(const LaneConfig& cfg, int64_t absStep) {
    const int len = cfg.noteSequenceLength;
    if (len <= 0 || len > kMaxNoteSequence)
        return cfg.midiNote;
    const int64_t wrapped = ((absStep % len) + len) % len;
    return cfg.noteSequence[static_cast<size_t>(wrapped)].pitch;
}

// The gate length for that position, in beats; 0 means "use the lane's own
// noteDuration", which is what an entry that sets no duration inherits.
inline float noteSequenceDuration(const LaneConfig& cfg, int64_t absStep) {
    const int len = cfg.noteSequenceLength;
    if (len <= 0 || len > kMaxNoteSequence)
        return 0.0f;
    const int64_t wrapped = ((absStep % len) + len) % len;
    return cfg.noteSequence[static_cast<size_t>(wrapped)].durationBeats;
}

// --- Phrase gating (M002 S04, GP06) ---

// Is this lane's own phrase gate open at `ppq`? The same arithmetic the engine
// uses, lifted out so a response lane can ask it of its source.
inline bool phraseGateOpenFor(const LaneConfig& cfg, double ppq) {
    const double lenPpq = static_cast<double>(cfg.phraseLength);
    const double cyclePpq = lenPpq + static_cast<double>(cfg.phraseGap);
    if (lenPpq <= 0.0 || cyclePpq <= 0.0)
        return true; // no gating
    double pos = std::fmod(ppq - static_cast<double>(cfg.phraseOffset), cyclePpq);
    if (pos < 0.0)
        pos += cyclePpq;
    return pos < lenPpq;
}

// M002 S04 (GP06). A response lane is open exactly when its call is closed.
//
// The lead-in shifts the response's view of the call's clock: a positive value
// makes the response see the call as ending sooner, so it opens early. That is
// the anticipation a responding drummer uses, and it is derived from absolute
// PPQ like every other gate, so a locate reproduces it.
//
// An ungated source has no closed half to answer. Rather than gating the
// response off a lane that is always open -- which would silence it entirely --
// the response falls back to its own settings.
inline bool responseGateOpen(const LaneConfig& cfg, const LaneConfig& source, double ppq) {
    if (cfg.responseSourceLane < 0)
        return phraseGateOpenFor(cfg, ppq);
    const double sourceLen = static_cast<double>(source.phraseLength);
    if (sourceLen <= 0.0 || sourceLen + static_cast<double>(source.phraseGap) <= 0.0)
        return phraseGateOpenFor(cfg, ppq);
    return !phraseGateOpenFor(source, ppq + static_cast<double>(cfg.responseLeadIn));
}

// --- Position weights (M002 S01, GP03) ---

// A weight scales a probability at a roll site; 1.0 is a no-op. Four named
// weights rather than one scalar: one number cannot mean attraction for adds,
// protection for drops, grammar for ghosts and shape for fills at once.
//
// Sources compose multiplicatively and an unset source contributes exactly
// 1.0, so a lane with nothing configured produces the pre-M002 arithmetic
// unchanged. This deliberately differs from M003's ruling that a subdivision
// profile takes precedence over cellSizes: those were two competing
// definitions of one grid, and combining them produced a placement nobody
// could reason about. These are probabilities, and composing is what
// probabilities do.
struct StepWeights {
    float add = 1.0f;   // mutation-add
    float drop = 1.0f;  // mutation-drop
    float ghost = 1.0f; // mutation-to-ghost
    float fill = 1.0f;  // fill-add
};

// Is a lane's reference to another lane usable? Mirrors the kotekan guard: out
// of range, self-reference, or a source pointing back is no reference at all.
// The caller supplies the back-reference because which field points back
// differs per feature.
inline bool referenceLaneUsable(int source, int self, int activeLaneCount, int sourcesBackReference) {
    if (source < 0 || source >= activeLaneCount || source == self)
        return false;
    return sourcesBackReference != self;
}

// M002 S02 (GP04). How much this step is favoured as a ghost.
//
// Funk ghosting is a gradient toward the next accent, not a blanket lift on
// weak steps: the "e" and "a" leading into a backbeat carry the lead-in that
// makes the accent land, and the step immediately after an accent is quieter.
// So distance-to-the-next-accent raises the weight and distance-from-the-last
// lowers it, and a step far from any accent sits nearer neutral than either.
//
// Pure arithmetic over a fixed-size array; runs on the audio thread.
//
// The accent positions come from the lane's OWN accent mask, read here rather
// than passed in. An earlier version took a pattern parameter and the engine
// passed the lane's onsets instead: on a fully-lit lane every step then read as
// accented and the weight was neutral everywhere. The unit tests could not see
// it because they passed the right thing; only a render-level case caught it.
// Removing the parameter removes the way to get it wrong.
inline float computeGhostWeight(const LaneConfig& cfg, int stepsInCycle, int step) {
    if (cfg.ghostGrammar <= 0.0f || stepsInCycle <= 0 || step < 0 || step >= stepsInCycle)
        return 1.0f;
    const auto accented = [&cfg](int i) { return cfg.accents.steps[static_cast<size_t>(i)] > 0.0f; };
    if (accented(step))
        return 1.0f; // an accented step is not a ghost candidate

    // Steps until the next accent, and since the last, wrapping the cycle.
    int ahead = -1;
    int behind = -1;
    for (int d = 1; d <= stepsInCycle; ++d) {
        const int f = (step + d) % stepsInCycle;
        if (ahead < 0 && accented(f))
            ahead = d;
        const int b = ((step - d) % stepsInCycle + stepsInCycle) % stepsInCycle;
        if (behind < 0 && accented(b))
            behind = d;
    }
    if (ahead < 0 || behind < 0)
        return 1.0f; // no accents at all: nothing to lead into

    // Proximity in [0, 1], 1 meaning adjacent. The approach raises the weight,
    // the departure lowers it, and the two cancel midway between accents.
    const float half = static_cast<float>(stepsInCycle) * 0.5f;
    const float approach = 1.0f - static_cast<float>(ahead) / half;
    const float departure = 1.0f - static_cast<float>(behind) / half;
    const float grammar = cfg.ghostGrammar > 1.0f ? 1.0f : cfg.ghostGrammar;

    const float w = 1.0f + grammar * (approach - departure);
    return w < 0.0f ? 0.0f : w;
}

// M002 S03 (GP05). How much this position is favoured for a fill.
//
// Fills cluster at phrase boundaries and resolve onto the downbeat. The weight
// rises with position through the phrase cycle, and the shape parameter
// controls how sharply: a low shape is close to linear, a high one concentrates
// the rise late.
//
// A lane with no phrase cycle has nothing to resolve onto, so the weight is
// neutral rather than a division by zero. The row calls for the composite
// convergence point there; that is a different source and is not invented here.
inline float computeFillWeight(const LaneConfig& cfg, double phrasePos, double phraseCycle) {
    if (cfg.fillPhraseShape <= 0.0f || phraseCycle <= 0.0)
        return 1.0f;
    double t = phrasePos / phraseCycle;
    t = t < 0.0 ? 0.0 : (t > 1.0 ? 1.0 : t);

    // shape in (0, 1] maps to an exponent: 1.0 is quadratic-ish concentration
    // late, lower values flatten toward linear.
    const float shape = cfg.fillPhraseShape > 1.0f ? 1.0f : cfg.fillPhraseShape;
    const double curved = std::pow(t, 1.0 + 2.0 * (1.0 - static_cast<double>(shape)));

    // The weight must REDISTRIBUTE, not merely add: it runs from 1 - shape at
    // the cycle's start to 1 + shape at its end, so early fills become rarer as
    // late ones become commoner. A weight that only ever raised the probability
    // could not shift the distribution at all once fills saturate -- the first
    // render-level case measured exactly 1800 early against 1800 late, with and
    // without the shape, and that is why this is signed around 1.0 rather than
    // anchored at it.
    return 1.0f + shape * static_cast<float>(2.0 * curved - 1.0);
}

// The weights for one step, given the reference lane's onset pattern.
//
// Pure arithmetic over a fixed-size array: this runs on the audio thread, per
// step, and allocates nothing. The roll VALUES are never touched -- only the
// thresholds they are compared against -- so determinism is unaffected and a
// locate reproduces the output exactly.
inline StepWeights computeStepWeights(const LaneConfig& cfg, const std::array<bool, kMaxSteps>& sourcePattern,
                                      int stepsInCycle, int step) {
    StepWeights w{};
    if (cfg.timelineSourceLane < 0 || cfg.timelineSourceLane == cfg.id)
        return w;
    if (step < 0 || step >= stepsInCycle || stepsInCycle <= 0)
        return w;

    const float strength =
        cfg.timelineStrength < -1.0f ? -1.0f : (cfg.timelineStrength > 1.0f ? 1.0f : cfg.timelineStrength);
    if (strength == 0.0f)
        return w;

    // The timeline either strikes this step or it does not. A struck step is
    // favoured by the strength; an unstruck one is disfavoured by it, so the
    // two move in opposite directions around the neutral 1.0 and an unset
    // strength leaves both exactly there.
    const bool aligned = sourcePattern[static_cast<size_t>(step)];
    const float shift = aligned ? strength : -strength;

    w.add = 1.0f + shift;
    w.fill = 1.0f + shift;
    // Protecting what attraction favours: a favoured step is less likely to be
    // dropped, which is the row's stated behaviour.
    w.drop = 1.0f - shift;

    // Clamp to non-negative: a probability scaled below zero is not a
    // probability, and strength is already bounded to [-1, 1].
    if (w.add < 0.0f)
        w.add = 0.0f;
    if (w.fill < 0.0f)
        w.fill = 0.0f;
    if (w.drop < 0.0f)
        w.drop = 0.0f;
    return w;
}

// --- Swing ratio (M001 S01, GP01) ---

// The long-to-short ratio swing produces at a given tempo and amount.
// 1.0 is straight, 2.0 is exact triplet.
//
// This reproduces the SHAPE Friberg & Sundström (2002) report -- a ratio near
// 3.5:1 at ballad tempi, narrowing toward straight as tempo approaches 300 BPM
// -- and the coefficients below are OURS, not transcribed from their tables.
// Refining them against a source in hand is therefore a data change needing no
// code. Claiming they were the measured values would be exactly the kind of
// citation the theory-audit programme existed to remove; the same framing
// applies to the jembe and samba profiles in presets.cpp.
//
// Pure arithmetic, no allocation: this is called from applyTimingShifts on the
// audio thread.
inline double swingRatioAt(double tempo, float amount) {
    const double a = amount < 0.0f ? 0.0 : (amount > 1.0f ? 1.0 : static_cast<double>(amount));
    if (a <= 0.0)
        return 1.0;

    // Normalised tempo position: 0 at 60 BPM and below, 1 at 300 and above.
    constexpr double kSlowBpm = 60.0;
    constexpr double kFastBpm = 300.0;
    double t = (tempo - kSlowBpm) / (kFastBpm - kSlowBpm);
    t = t < 0.0 ? 0.0 : (t > 1.0 ? 1.0 : t);

    // Widest ratio at the slow end, essentially straight at the fast end.
    constexpr double kWidest = 3.5;
    constexpr double kNarrowest = 1.1;
    const double full = kWidest + (kNarrowest - kWidest) * t;

    // The amount scales between straight and the tempo's full ratio, so
    // amount == 0 is straight at every tempo and the parameter keeps meaning
    // what it meant.
    return 1.0 + (full - 1.0) * a;
}

// The fraction of a step by which swing displaces the off-note, for a given
// ratio. A ratio of 2:1 puts the off-note two thirds of the way through the
// pair, which is 1/6 of the pair late -- the same displacement the fixed
// mapping produces at amount 1.0, so the two agree where they should.
inline double swingOffsetFraction(double ratio) {
    if (ratio <= 1.0)
        return 0.0;
    return ratio / (ratio + 1.0) - 0.5;
}

// --- Swing cell grouping (M003 S02, EC09) ---

struct SwingCellInfo {
    bool valid = false;
    int cell = 0;
    int positionInCell = 0;
    int cellSize = 0;
    // Issue #157 specifies the displaced pulse as "the final subdivision of
    // each 2- or 3-group", not the odd-parity one. On 2+2+3 the two readings
    // coincide -- both give steps 1, 3, 5 -- so an implementation of the wrong
    // one looks correct against the rachenitsa and diverges on 2+3+2.
    [[nodiscard]] bool isCellTail() const { return valid && positionInCell == cellSize - 1; }
};

// Map a step to the cell it falls in and its position within that cell.
// Returns an invalid result -- never a guess -- when the lane declares no
// grouping, when the sizes do not account for exactly stepsInCycle steps, or
// when the step is out of range. A grouping that does not add up is a
// configuration error, not a licence to read past the end of the array.
inline SwingCellInfo swingCellFor(const LaneConfig& cfg, int step, int stepsInCycle) {
    SwingCellInfo info{};
    if (cfg.swingCellCount <= 0 || cfg.swingCellCount > kMaxSteps)
        return info;
    if (step < 0 || stepsInCycle <= 0 || step >= stepsInCycle)
        return info;

    int total = 0;
    for (int c = 0; c < cfg.swingCellCount; ++c) {
        if (cfg.swingCellSizes[static_cast<size_t>(c)] <= 0)
            return info;
        total += cfg.swingCellSizes[static_cast<size_t>(c)];
    }
    if (total != stepsInCycle)
        return info;

    int remaining = step;
    for (int c = 0; c < cfg.swingCellCount; ++c) {
        const int size = cfg.swingCellSizes[static_cast<size_t>(c)];
        if (remaining < size) {
            info.valid = true;
            info.cell = c;
            info.positionInCell = remaining;
            info.cellSize = size;
            return info;
        }
        remaining -= size;
    }
    return info;
}

// --- Macros ---

// region:macro-values
struct MacroValues {
    float complexity = 0.5f;
    float density = 0.5f;
    float syncopation = 0.0f;
    float swing = 0.0f;
    float tension = 0.0f;
    float humanize = 0.0f;
};
// endregion:macro-values

// --- Note Map (global output pitch remapping) ---

struct NoteMap {
    std::array<int16_t, 128> map{};

    NoteMap() {
        for (int i = 0; i < 128; ++i)
            map[static_cast<size_t>(i)] = static_cast<int16_t>(i);
    }

    int16_t apply(int16_t note) const {
        if (note >= 0 && note < 128)
            return map[static_cast<size_t>(note)];
        return note;
    }

    void reset() {
        for (int i = 0; i < 128; ++i)
            map[static_cast<size_t>(i)] = static_cast<int16_t>(i);
    }
};

// --- Groove State (full serializable patch) ---

// region:groove-state
struct GrooveState {
    std::array<LaneConfig, kMaxLanes> lanes{};
    int activeLaneCount = 4;
    std::array<Envelope, kMaxGlobalEnvelopes> globalEnvelopes{};
    int globalEnvelopeCount = 0;
    MacroValues macros{};
    uint64_t seed = 0;
    int globalDensityCeiling = 0;
    // Transient momentary control (NOT serialized): when true, the current
    // render pass forces every bar to render as a fill bar for lanes,
    // independent of each lane's fillEveryNBars. The plugin pulses this for a
    // single render from a manual-fill trigger, then clears it.
    bool fillManualTrigger = false;
};
// endregion:groove-state

} // namespace poly
