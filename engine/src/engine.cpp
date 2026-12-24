// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2024-2026 Jim Kennedy
#include "poly/engine.h"

#include <algorithm>
#include <cmath>

#include "poly/envelope.h"
#include "poly/euclidean.h"
#include "poly/rng.h"

namespace poly {

static constexpr double kPpqPerBar = 4.0;
static constexpr double kMsPerMinute = 60000.0;
static constexpr float kMidiVelocityMax = 127.0f;
static constexpr float kMutationDropThreshold = 0.4f;
static constexpr float kMutationGhostThreshold = 0.7f;
// M073 S02: Explicit per-step accents apply this deterministic proportional-headroom
// boost (accentVal * boost * remaining-headroom) unconditionally — decoupled from the
// emphasisProb roll. The headroom factor keeps a mid-velocity lane strictly below 1.0
// (never saturates) while staying proportional to the graduated accent value.
static constexpr float kAccentVelocityBoost = 0.6f;
// Probabilistic emphasis is a *separate*, additive nudge (driven by emphasisProb and
// the AccentBias envelope) that stacks on top of the deterministic accent but never
// gates it.
static constexpr float kEmphasisVelocityBoost = 0.15f;
static constexpr float kHumanizeEnvelopeScale = 10.0f;
static constexpr double kTimingSafetyMarginMs = 20.0;
static constexpr double kDefaultDurationFraction = 0.5;
static constexpr double kSwingSyncopationDivisor = 3.0;

static double stepPpq(const Cycle& cycle) {
    return kPpqPerBar / cycle.subdivision;
}

struct EnvelopeMods {
    float velocity = 1.0f;
    float probability = 0.0f;
    float accent = 0.0f;
    float duration = 1.0f;
    float humanize = 0.0f;
    float activation = 0.0f;
    float fill = 0.0f;
};

static void accumulateEnvelope(const Envelope& env, double ppq, double ppqPerBar, EnvelopeMods& mods) {
    double phase = computeEnvelopePhase(ppq, env.periodBars, env.phaseOffset, ppqPerBar);
    float value = evaluateShapeFull(env, static_cast<float>(phase));
    switch (env.target) {
    case EnvTarget::Velocity:
        mods.velocity *= (1.0f - env.depth * (1.0f - value));
        break;
    case EnvTarget::Density:
    case EnvTarget::Probability:
        mods.probability += env.depth * (value * 2.0f - 1.0f);
        break;
    case EnvTarget::AccentBias:
        mods.accent += env.depth * (value * 2.0f - 1.0f);
        break;
    case EnvTarget::NoteLength:
        mods.duration *= (1.0f - env.depth * (1.0f - value));
        break;
    case EnvTarget::TimingLooseness:
        mods.humanize += env.depth * value;
        break;
    case EnvTarget::ActivationWeight:
        mods.activation += env.depth * (value * 2.0f - 1.0f);
        break;
    case EnvTarget::FillLikelihood:
        mods.fill += env.depth * value;
        break;
    }
}

static EnvelopeMods computeEnvelopeMods(const LaneConfig& cfg, const GrooveState& state, double ppq, double ppqPerBar) {
    EnvelopeMods mods{};
    for (int e = 0; e < cfg.envelopeCount; ++e) {
        const auto& ea = cfg.envelopes[static_cast<size_t>(e)];
        if (!ea.active)
            continue;
        accumulateEnvelope(ea.envelope, ppq, ppqPerBar, mods);
    }
    for (int e = 0; e < state.globalEnvelopeCount; ++e) {
        accumulateEnvelope(state.globalEnvelopes[static_cast<size_t>(e)], ppq, ppqPerBar, mods);
    }
    return mods;
}

static void buildLanePattern(const LaneConfig& cfg, const GrooveState& state, int lane,
                             std::array<bool, kMaxSteps>& pattern) {
    pattern = {};
    if (cfg.timeline) {
        int patLen = cfg.fixedPatternLength > 0 ? cfg.fixedPatternLength : cfg.cycle.steps;
        for (int s = 0; s < patLen && s < kMaxSteps; ++s)
            pattern[static_cast<size_t>(s)] = cfg.fixedPattern[static_cast<size_t>(s)];
    } else {
        // region:kotekan
        bool useKotekan = cfg.kotekanSourceLane >= 0 && cfg.kotekanSourceLane < state.activeLaneCount &&
                          cfg.kotekanSourceLane != lane;
        if (useKotekan) {
            const auto& src = state.lanes[static_cast<size_t>(cfg.kotekanSourceLane)];
            if (src.kotekanSourceLane == lane)
                useKotekan = false;
        }
        if (useKotekan) {
            const auto& src = state.lanes[static_cast<size_t>(cfg.kotekanSourceLane)];
            // groove-spec M001/S01 (PS01). What the source plays, not what its
            // Euclidean settings describe: a timeline lane plays fixedPattern,
            // over fixedPatternLength when that is set, and ignores the rest.
            std::array<bool, kMaxSteps> srcPattern{};
            const int srcSteps = src.timeline && src.fixedPatternLength > 0 ? src.fixedPatternLength : src.cycle.steps;
            if (src.timeline) {
                for (int s = 0; s < srcSteps && s < kMaxSteps; ++s)
                    srcPattern[static_cast<size_t>(s)] = src.fixedPattern[static_cast<size_t>(s)];
            } else {
                euclidean(src.hitCount, src.cycle.steps, src.rotation, srcPattern);
            }
            // M002 S01 (EC06). The mode picks which index of the source is
            // complemented. NyogCag reads the source step for step -- the
            // pre-M002 behaviour, byte-identical. Telu and Empat read it modulo
            // a cell length, so the interlock repeats on a three- or four-pulse
            // cell instead of tracking the source across the whole cycle.
            int cell = 0;
            if (cfg.kotekanMode == KotekanMode::Telu)
                cell = 3;
            else if (cfg.kotekanMode == KotekanMode::Empat)
                cell = 4;
            int complementHits = 0;
            for (int s = 0; s < cfg.cycle.steps && s < srcSteps; ++s) {
                const int srcStep = cell > 0 ? (s % cell) : s;
                pattern[static_cast<size_t>(s)] = !srcPattern[static_cast<size_t>(srcStep)];
                if (pattern[static_cast<size_t>(s)])
                    ++complementHits;
            }
            for (int s = srcSteps; s < cfg.cycle.steps; ++s) {
                pattern[static_cast<size_t>(s)] = true;
                ++complementHits;
            }
            // M002 S01 task 6. theory-gamelan Rule 1: "the composite must be
            // continuous … gaps in the composite are errors". A cell mode reads
            // the source modulo the cell length, so it can leave a pulse that
            // neither part strikes — Empat did, at pulses 4 and 7 of the
            // Balinese Kotekan patch. Real kotekan figures are composed as a
            // pair and are continuous by construction; a periodic complement of
            // an unrelated Euclidean source is not. Fill those pulses so the
            // composite is continuous whatever the mode. NyogCag is already the
            // exact complement and has no gaps to fill.
            if (cell > 0) {
                for (int s = 0; s < cfg.cycle.steps && s < srcSteps; ++s) {
                    if (!srcPattern[static_cast<size_t>(s)] && !pattern[static_cast<size_t>(s)]) {
                        pattern[static_cast<size_t>(s)] = true;
                        ++complementHits;
                    }
                }
            }
            // MEM095 / M070 "Kotekan Interlock": a macro-saturated source
            // (hitCount == cycle.steps, reachable dynamically via the complexity/
            // density macros) makes srcPattern all-true, so !srcPattern is
            // all-false and the sangsih complement goes entirely silent — the
            // interlocking pair collapses to a single line. When the derived
            // complement is fully silent, fall back to the lane's own Euclidean
            // pattern so the complement keeps at least one interlocking hit. This
            // only fires when complementHits == 0, so every non-saturated pattern
            // stays byte-identical (determinism golden tests unaffected).
            if (complementHits == 0)
                euclidean(cfg.hitCount, cfg.cycle.steps, cfg.rotation, pattern);
            // M002 S01 (EC06). Structural overlap: the points at which both
            // parts strike, which Rule 4 says mark cadences, phrase joins and
            // angsel figures. Forced on rather than toggled -- the point is a
            // shared strike, so the step must sound in both parts whatever the
            // complement said. Overlap 0 leaves the strict complement
            // untouched, which is why every pre-M002 preset is byte-identical.
            if (cfg.kotekanOverlap > 0 && cfg.cycle.steps > 0) {
                const int mid = cfg.cycle.steps / 2;
                const int phrase = cfg.phraseLength > 0.0f ? 1 : mid;
                const int points[3] = {0, phrase, mid};
                for (int i = 0; i < 3 && i < cfg.kotekanOverlap; ++i) {
                    const int step = points[i];
                    if (step >= 0 && step < cfg.cycle.steps)
                        pattern[static_cast<size_t>(step)] =
                            srcPattern[static_cast<size_t>(cell > 0 ? (step % cell) : step)]
                                ? true
                                : pattern[static_cast<size_t>(step)];
                }
            }
            // endregion:kotekan
        } else {
            euclidean(cfg.hitCount, cfg.cycle.steps, cfg.rotation, pattern);
        }
    }
}

static float computeMaxEnvelopeHumanizeMs(const LaneConfig& cfg, const GrooveState& state) {
    float maxMs = 0.0f;
    for (int e = 0; e < cfg.envelopeCount; ++e) {
        const auto& ea = cfg.envelopes[static_cast<size_t>(e)];
        if (ea.active && ea.envelope.target == EnvTarget::TimingLooseness)
            maxMs += std::abs(ea.envelope.depth) * kHumanizeEnvelopeScale;
    }
    for (int e = 0; e < state.globalEnvelopeCount; ++e) {
        if (state.globalEnvelopes[static_cast<size_t>(e)].target == EnvTarget::TimingLooseness)
            maxMs += std::abs(state.globalEnvelopes[static_cast<size_t>(e)].depth) * kHumanizeEnvelopeScale;
    }
    return maxMs;
}

// M045 S01 T01: classifyStep supersedes shouldEmitStep. Returns one of five
// outcomes so the caller can both decide whether to emit a NoteEvent and
// record a truthful EmissionEvent for the display: Base/Ghost/Add all emit;
// Drop suppresses an on-pattern hit (mutation or probability/activation/fill
// cull); Silent means an off-pattern step that never fired — nothing worth
// recording.
enum class StepOutcome : uint8_t {
    Base = 0,
    Ghost = 1,
    Add = 2,
    Drop = 3,
    Silent = 255,
};

static StepOutcome classifyStep(const LaneConfig& cfg, const GrooveState& state, int64_t absStep, int64_t cycleStep,
                                bool isPatternStep, bool isAnchor, const EnvelopeMods& mods, int stepsInCycle,
                                bool isFillBar, const StepWeights& weights, float phraseFillWeight) {
    // M073 S01: A base velocity of exactly zero mutes the lane entirely. The
    // emission decision below never consults velocity magnitude, and
    // computeStepVelocity's ghost-floor clamp can raise a 0 back up — so
    // without this short-circuit a muted lane would still emit NoteEvents
    // (violating R002). Returning Silent (not Drop) also records no phantom
    // EmissionEvent, keeping the truthful-display contract intact. The gate is
    // on baseVelocity == 0 (pre-clamp), not the post-ghost-floor value, and
    // triggers only at exactly 0 so nonzero output is byte-identical.
    if (cfg.baseVelocity == 0)
        return StepOutcome::Silent;

    const bool wasPatternStep = isPatternStep;
    bool mutatedToGhost = false;

    if (cfg.mutationRate > 0.0f && !isAnchor) {
        int64_t cycleIndex = (absStep >= 0) ? absStep / stepsInCycle : (absStep - stepsInCycle + 1) / stepsInCycle;
        float mutRoll =
            deterministicRand(laneEffectiveSeed(cfg, state.seed), cfg.id, cycleIndex * kMaxSteps + cycleStep, 8);
        if (mutRoll < cfg.mutationRate) {
            float typeRoll =
                deterministicRand(laneEffectiveSeed(cfg, state.seed), cfg.id, cycleIndex * kMaxSteps + cycleStep, 9);
            // M002 S01 (GP03). The weights scale the THRESHOLDS, never the roll:
            // perturbing the random value would break the determinism the
            // engine's whole contract rests on. With no timeline configured
            // every weight is exactly 1.0 and this is the pre-M002 arithmetic.
            //
            // typeRoll's thresholds are cumulative -- drop, then ghost, then
            // add -- so scaling the drop edge moves where ghost begins, and the
            // add band absorbs whatever the two below it leave. Weighting the
            // drop edge down therefore widens the add band, which is exactly
            // the intent: a timeline-aligned step is protected from drops and
            // more available for adds.
            const float dropEdge = kMutationDropThreshold * weights.drop;
            const float ghostEdge = dropEdge + (kMutationGhostThreshold - kMutationDropThreshold) * weights.ghost;
            if (typeRoll < dropEdge) {
                if (isPatternStep)
                    isPatternStep = false;
            } else if (typeRoll < ghostEdge) {
                if (isPatternStep)
                    mutatedToGhost = true;
            } else {
                if (!isPatternStep)
                    isPatternStep = true;
            }
        }
    }

    auto notEmitted = [wasPatternStep]() { return wasPatternStep ? StepOutcome::Drop : StepOutcome::Silent; };

    if (!isAnchor) {
        if (!isPatternStep) {
            // M034 S01: deterministic bar-gated fill. On a fill bar (absolute
            // bar index a multiple of the lane's fillEveryNBars, or a manual
            // fill pulse) an off-pattern step fires as an Add with no
            // probabilistic dice — the bar gate itself is the deterministic
            // decision, so activation/probability culling below is bypassed.
            // fillEveryNBars=0 with no manual pulse leaves isFillBar false, so
            // this branch is never taken and output is byte-identical.
            if (isFillBar)
                return StepOutcome::Add;
            if (mods.fill <= 0.0f)
                return notEmitted();
            float fillProb = std::clamp(mods.fill, 0.0f, 1.0f);
            float fillRoll = deterministicRand(laneEffectiveSeed(cfg, state.seed), cfg.id, absStep, 4);
            // M002 S01 (GP03): fills are attracted toward the timeline too.
            // M002 S03 (GP05): and concentrate toward the phrase boundary. The
            // phrase weight is applied here rather than in laneStepWeights
            // because it depends on the step's PPQ position within the phrase
            // cycle, which the composition helper does not have.
            fillProb *= weights.fill * phraseFillWeight;
            if (fillRoll >= fillProb)
                return notEmitted();
        }

        if (mods.activation < 0.0f) {
            float activationProb = std::clamp(1.0f + mods.activation, 0.0f, 1.0f);
            float actRoll = deterministicRand(laneEffectiveSeed(cfg, state.seed), cfg.id, absStep, 5);
            if (actRoll >= activationProb)
                return notEmitted();
        }

        float effectiveProb = std::clamp(cfg.probability + mods.probability, 0.0f, 1.0f);
        float probRoll = deterministicRand(laneEffectiveSeed(cfg, state.seed), cfg.id, absStep, 0);
        if (probRoll >= effectiveProb)
            return notEmitted();
    }

    if (mutatedToGhost)
        return StepOutcome::Ghost;
    if (wasPatternStep)
        return StepOutcome::Base;
    return StepOutcome::Add;
}

static float computeStepVelocity(const LaneConfig& cfg, const GrooveState& state, int64_t absStep, int64_t cycleStep,
                                 const EnvelopeMods& mods, bool mutatedToGhost) {
    float velBase = cfg.baseVelocity / kMidiVelocityMax;
    float velRand = deterministicRand(laneEffectiveSeed(cfg, state.seed), cfg.id, absStep, 1);
    float spread = cfg.velocitySpread * (velRand * 2.0f - 1.0f);
    float vel = velBase + spread;

    float accentVal = cfg.accents.steps[static_cast<size_t>(cycleStep)];
    if (accentVal > 0.0f) {
        // Deterministic explicit accent: always boosts a set step, independent of the
        // emphasisProb roll and of the seed. Proportional-headroom form so a
        // mid-velocity lane lands strictly between its base and 1.0 (no saturation).
        vel += accentVal * kAccentVelocityBoost * (1.0f - vel);

        // Probabilistic emphasis remains a separate additive layer that stacks on top
        // of the deterministic accent (never gates it): the emphasisProb roll, biased
        // by the AccentBias envelope, occasionally adds a further nudge.
        float effectiveEmphasis = std::clamp(cfg.emphasisProb + mods.accent, 0.0f, 1.0f);
        if (effectiveEmphasis > 0.0f) {
            float emphRoll = deterministicRand(laneEffectiveSeed(cfg, state.seed), cfg.id, absStep, 2);
            if (emphRoll < effectiveEmphasis) {
                vel += accentVal * kEmphasisVelocityBoost * (1.0f - vel);
            }
        }
    }

    float ghostFloor = cfg.ghostFloor / kMidiVelocityMax;
    if (vel < ghostFloor)
        vel = ghostFloor;

    vel *= mods.velocity;
    vel = std::clamp(vel, 0.0f, 1.0f);

    if (mutatedToGhost)
        vel = ghostFloor;

    return vel;
}

static double applyTimingShifts(const LaneConfig& cfg, const TransportContext& tc, const GrooveState& state, double ppq,
                                double stepDurPpq, int64_t absStep, int64_t cycleStep, float humanizeMod,
                                int stepsInCycle) {
    // M003 S02 (EC09). Swing belongs to the cell, not to the bar. Issue #157
    // states the displaced pulse precisely: "the final subdivision of each 2-
    // or 3-group". On a 2+2+3 lane (cycleStep % 2) displaces steps 1, 3 and 5,
    // and so does odd-parity-within-cell -- the two coincide, which is why an
    // implementation of the wrong rule passes against the rachenitsa. The tail
    // rule gives 1, 3 and 6, and the three-cell's internal division then
    // differs from the two-cells'. With no grouping declared the predicate is
    // the step's own parity, which is the pre-M003 behaviour exactly.
    const SwingCellInfo swingCell = swingCellFor(cfg, static_cast<int>(cycleStep), stepsInCycle);
    const bool swingThisStep = swingCell.valid ? swingCell.isCellTail() : ((cycleStep % 2) == 1);

    if (cfg.swingAmount > 0.0f && swingThisStep) {
        // M001 S01 (GP01). Fixed is the pre-M001 arithmetic byte for byte;
        // TempoAdaptive derives the displacement from the tempo, which is what
        // 12-jazz.mdx already teaches swing does. The two agree at a 2:1 ratio,
        // so the adaptive path is a widening rather than a different feel.
        if (cfg.swingMode == SwingMode::TempoAdaptive) {
            ppq += swingOffsetFraction(swingRatioAt(tc.tempo, cfg.swingAmount)) * 2.0 * stepDurPpq;
        } else {
            ppq += static_cast<double>(cfg.swingAmount) * stepDurPpq * (1.0 / kSwingSyncopationDivisor);
        }
    }
    if (cfg.syncopationOffset > 0.0f && !swingThisStep) {
        ppq += static_cast<double>(cfg.syncopationOffset) * stepDurPpq * (1.0 / kSwingSyncopationDivisor);
    }

    float stepTimingMs = cfg.microTimingMs[static_cast<size_t>(cycleStep)];
    if (stepTimingMs != 0.0f && tc.tempo > 0.0) {
        ppq += static_cast<double>(stepTimingMs) * tc.tempo / kMsPerMinute;
    }

    float effectiveHumanize = cfg.humanizeMs + humanizeMod * kHumanizeEnvelopeScale;
    if (effectiveHumanize > 0.0f && tc.tempo > 0.0) {
        double jitterPpq = static_cast<double>(effectiveHumanize) * tc.tempo / kMsPerMinute;
        // M001 S02 (GP02). Same call site, same inputs, different fluctuation
        // shape: WhiteNoise is the pre-M001 draw byte for byte, Correlated
        // drifts. correlatedNoise already returns [-1, 1], where the raw draw
        // needs the *2-1 rescale.
        const float jitter =
            (cfg.humanizeMode == HumanizeMode::Correlated)
                ? correlatedNoise(laneEffectiveSeed(cfg, state.seed), cfg.id, absStep)
                : deterministicRand(laneEffectiveSeed(cfg, state.seed), cfg.id, absStep, 3) * 2.0f - 1.0f;
        ppq += jitterPpq * static_cast<double>(jitter);
    }

    if (cfg.timingOffsetMs != 0.0f && tc.tempo > 0.0) {
        ppq += static_cast<double>(cfg.timingOffsetMs) * tc.tempo / kMsPerMinute;
    }

    if (ppq < 0.0)
        ppq = 0.0;

    return ppq;
}

struct LaneRenderContext {
    std::array<bool, kMaxSteps> pattern{};
    AdditiveCellInfo additive{};
    double sPpq = 0.0;
    double cyclePpqLen = 0.0;
    double maxTimingShift = 0.0;
    int64_t firstStep = 0;
    int64_t lastStep = 0;
    double phraseLenPpq = 0.0;
    double phraseCyclePpq = 0.0;
    double phraseOffPpq = 0.0;
    bool hasPhraseGating = false;
    bool isAdditive = false;
    // M049 S02 (E2): authoritative cycle length for wrap. In timeline mode with
    // fixedPatternLength > 0, the pattern's own length governs playback wrap —
    // otherwise a lane with fixedPatternLength=10 / cycle.steps=16 plays 16
    // steps with a 6-step silent tail, contradicting every editor that shows
    // only the fixedPatternLength slots as editable.
    int stepsInCycle = 0;
    // M002 S01 (GP03). The reference timeline's onsets, resolved once per lane
    // per block exactly as the kotekan source pattern is. Lives here rather
    // than on LaneConfig deliberately: it is per-render, must never reach
    // serialised state, and storing per-step weights on the lane instead would
    // have cost about 8 KB on a struct copied three times per block.
    std::array<bool, kMaxSteps> timelinePattern{};
    bool hasTimeline = false;
    // M002 S04 (GP06). The lane this one answers, resolved with the SAME guard
    // M002/S01 built for the timeline reference -- that reuse is why this slice
    // shares a milestone with the weighting rather than having one of its own.
    int responseSource = -1;
};

static LaneRenderContext prepareLaneContext(const LaneConfig& cfg, const GrooveState& state, int lane,
                                            const TransportContext& tc) {
    LaneRenderContext ctx{};
    buildLanePattern(cfg, state, lane, ctx.pattern);

    const double tempoScale = (cfg.tempoMultiplier > 0.0f) ? 1.0 / static_cast<double>(cfg.tempoMultiplier) : 1.0;
    ctx.sPpq = stepPpq(cfg.cycle) * tempoScale;
    // M002 S01 (GP03). Resolve the reference timeline's onsets, mirroring the
    // kotekan resolution and its mutual-reference guard: a lane that names a
    // source which names it back gets no weighting rather than a guess.
    if (cfg.timelineSourceLane >= 0 && cfg.timelineStrength != 0.0f) {
        const auto& src =
            state.lanes[static_cast<size_t>(cfg.timelineSourceLane < kMaxLanes ? cfg.timelineSourceLane : 0)];
        if (referenceLaneUsable(cfg.timelineSourceLane, lane, state.activeLaneCount, src.timelineSourceLane)) {
            if (src.timeline && src.fixedPatternLength > 0) {
                ctx.timelinePattern = src.fixedPattern;
            } else {
                euclidean(src.hitCount, src.cycle.steps, src.rotation, ctx.timelinePattern);
            }
            ctx.hasTimeline = true;
        }
    }

    if (cfg.responseSourceLane >= 0) {
        const auto& src =
            state.lanes[static_cast<size_t>(cfg.responseSourceLane < kMaxLanes ? cfg.responseSourceLane : 0)];
        if (referenceLaneUsable(cfg.responseSourceLane, lane, state.activeLaneCount, src.responseSourceLane))
            ctx.responseSource = cfg.responseSourceLane;
    }

    ctx.additive = computeAdditiveCells(cfg);
    if (tempoScale != 1.0 && ctx.additive.count > 0) {
        for (int c = 0; c < ctx.additive.count; ++c)
            ctx.additive.cumPpq[static_cast<size_t>(c)] *= tempoScale;
        ctx.additive.totalPpq *= tempoScale;
    }
    ctx.isAdditive = ctx.additive.count > 0;
    // M049 S02 (E2): fixedPatternLength governs wrap in timeline mode.
    if (ctx.isAdditive)
        ctx.stepsInCycle = ctx.additive.count;
    else if (cfg.timeline && cfg.fixedPatternLength > 0)
        ctx.stepsInCycle = cfg.fixedPatternLength;
    else
        ctx.stepsInCycle = cfg.cycle.steps;
    ctx.cyclePpqLen = ctx.isAdditive ? ctx.additive.totalPpq : (ctx.stepsInCycle * ctx.sPpq);

    double maxStepDur = ctx.sPpq;
    if (ctx.isAdditive) {
        // M003 S01 (EC08): on the profile path cellSizes is not the step
        // length -- it is unset, so reading it here leaves the bound at the
        // base step while a profiled step can be longer. Derive the longest
        // step from the cumulative positions, which are correct on both paths.
        for (int c = 0; c < ctx.additive.count; ++c) {
            double next =
                (c + 1 < ctx.additive.count) ? ctx.additive.cumPpq[static_cast<size_t>(c + 1)] : ctx.additive.totalPpq;
            maxStepDur = std::max(maxStepDur, next - ctx.additive.cumPpq[static_cast<size_t>(c)]);
        }
    }
    ctx.maxTimingShift = 0.0;
    // M001 S01 (GP01): the lookahead must track the widened range. Issue #149
    // names this itself -- an adaptive lane at a slow tempo displaces further
    // than the fixed /3 ceiling, and a bound left at that figure drops the
    // displaced onset at a block boundary.
    if (cfg.swingMode == SwingMode::TempoAdaptive) {
        ctx.maxTimingShift +=
            swingOffsetFraction(swingRatioAt(tc.tempo, std::max(0.0f, cfg.swingAmount))) * 2.0 * maxStepDur;
    } else {
        ctx.maxTimingShift +=
            static_cast<double>(std::max(0.0f, cfg.swingAmount)) * maxStepDur / kSwingSyncopationDivisor;
    }
    ctx.maxTimingShift +=
        static_cast<double>(std::max(0.0f, cfg.syncopationOffset)) * maxStepDur / kSwingSyncopationDivisor;
    if (tc.tempo > 0.0) {
        float envHumanizeMs = computeMaxEnvelopeHumanizeMs(cfg, state);
        ctx.maxTimingShift +=
            static_cast<double>(std::max(0.0f, cfg.humanizeMs) + envHumanizeMs) * tc.tempo / kMsPerMinute;
        ctx.maxTimingShift += std::abs(static_cast<double>(cfg.timingOffsetMs)) * tc.tempo / kMsPerMinute;
        ctx.maxTimingShift += kTimingSafetyMarginMs * tc.tempo / kMsPerMinute;
    }

    if (ctx.isAdditive) {
        int64_t firstCycle = static_cast<int64_t>(std::floor((tc.ppqStart - ctx.maxTimingShift) / ctx.cyclePpqLen));
        int64_t lastCycle = static_cast<int64_t>(std::floor((tc.ppqEnd + ctx.maxTimingShift) / ctx.cyclePpqLen)) + 1;
        ctx.firstStep = firstCycle * ctx.additive.count;
        ctx.lastStep = lastCycle * ctx.additive.count;
    } else {
        ctx.firstStep = static_cast<int64_t>(std::floor((tc.ppqStart - ctx.maxTimingShift) / ctx.sPpq));
        ctx.lastStep = static_cast<int64_t>(std::ceil((tc.ppqEnd + ctx.maxTimingShift) / ctx.sPpq));
    }

    ctx.hasPhraseGating = cfg.phraseLength > 0.0f;
    ctx.phraseLenPpq = static_cast<double>(cfg.phraseLength);
    ctx.phraseCyclePpq = ctx.phraseLenPpq + static_cast<double>(cfg.phraseGap);
    ctx.phraseOffPpq = static_cast<double>(cfg.phraseOffset);

    return ctx;
}

// M002 S03 (GP05). The fill weight for a PPQ position, from the lane's phrase
// cycle. Separate from laneStepWeights because it needs the position, not the
// step index: the phrase cycle is measured in beats and need not align to steps.
static float phraseFillWeightAt(const LaneConfig& cfg, const LaneRenderContext& ctx, double ppq) {
    if (!ctx.hasPhraseGating || ctx.phraseCyclePpq <= 0.0)
        return 1.0f;
    double phrasePos = std::fmod(ppq - ctx.phraseOffPpq, ctx.phraseCyclePpq);
    if (phrasePos < 0.0)
        phrasePos += ctx.phraseCyclePpq;
    return computeFillWeight(cfg, phrasePos, ctx.phraseCyclePpq);
}

// M002 (GP03, GP04). Every weight source this lane has, composed.
//
// Sources multiply and an unset source contributes exactly 1.0, so a lane with
// nothing configured yields all-neutral weights and therefore the pre-M002
// arithmetic. This deliberately differs from M003's precedence ruling for
// subdivision profiles against cellSizes: those were two competing definitions
// of one grid, where these are probabilities, and composing is what
// probabilities do.
static StepWeights laneStepWeights(const LaneConfig& cfg, const LaneRenderContext& ctx, int step) {
    StepWeights w{};
    if (ctx.hasTimeline)
        w = computeStepWeights(cfg, ctx.timelinePattern, ctx.stepsInCycle, step);
    w.ghost *= computeGhostWeight(cfg, ctx.stepsInCycle, step);
    return w;
}

static void computeStepPpqAndDuration(const LaneRenderContext& ctx, const LaneConfig& cfg, int64_t absStep, double& ppq,
                                      double& stepDurPpq) {
    if (ctx.isAdditive) {
        int localCell = static_cast<int>(((absStep % ctx.additive.count) + ctx.additive.count) % ctx.additive.count);
        int64_t cycleIdx =
            (absStep >= 0) ? absStep / ctx.additive.count : (absStep - ctx.additive.count + 1) / ctx.additive.count;
        ppq = static_cast<double>(cycleIdx) * ctx.cyclePpqLen + ctx.additive.cumPpq[static_cast<size_t>(localCell)];
        stepDurPpq = cfg.cellSizes[static_cast<size_t>(localCell)] * ctx.sPpq;
    } else {
        ppq = static_cast<double>(absStep) * ctx.sPpq;
        stepDurPpq = ctx.sPpq;
    }
}

static bool passesPhraseGating(const LaneConfig& cfg, const GrooveState& state, const LaneRenderContext& ctx,
                               double ppq) {
    // M002 S04 (GP06). A response lane's gate is the complement of its call's.
    if (ctx.responseSource >= 0)
        return responseGateOpen(cfg, state.lanes[static_cast<size_t>(ctx.responseSource)], ppq);
    if (!ctx.hasPhraseGating || ctx.phraseCyclePpq <= 0.0)
        return true;
    double phrasePos = std::fmod(ppq - ctx.phraseOffPpq, ctx.phraseCyclePpq);
    if (phrasePos < 0.0)
        phrasePos += ctx.phraseCyclePpq;
    return phrasePos < ctx.phraseLenPpq;
}

// region:drift-accumulator
static int64_t computeDriftedCycleStep(const LaneConfig& cfg, const LaneRenderContext& ctx, int64_t absStep,
                                       double ppq) {
    int stepsInCycle = ctx.stepsInCycle;
    int64_t cycleStep = ((absStep % stepsInCycle) + stepsInCycle) % stepsInCycle;
    if (cfg.driftRate != 0.0f) {
        double barPos = ppq / kPpqPerBar;
        auto driftSteps = static_cast<int64_t>(std::floor(barPos * static_cast<double>(cfg.driftRate)));
        cycleStep = ((cycleStep + driftSteps) % stepsInCycle + stepsInCycle) % stepsInCycle;
    }
    return cycleStep;
}
// endregion:drift-accumulator

static void buildNoteEvent(NoteEventBuffer& out, const LaneConfig& cfg, int lane, double ppq, float vel,
                           double stepDurPpq, const EnvelopeMods& mods, int64_t absStep) {
    NoteEvent ev{};
    ev.ppqPosition = ppq;
    // M003 S01 (GP07). The lane's sequence supplies the pitch when it has one,
    // indexed by absolute step position rather than hit ordinal -- so it phases
    // against the cycle, a locate reproduces it, and a mutation dropping a hit
    // does not re-voice everything after it.
    ev.pitch = noteSequencePitch(cfg, absStep);
    ev.velocity = vel;
    // The entry's duration is GATE LENGTH ONLY. The onset above is the step
    // grid's, so a sequence never becomes a second mechanism for placing notes
    // beside subdivisionProfile and cellSizes. See M003-decisions.md.
    const float entryDuration = noteSequenceDuration(cfg, absStep);
    double baseDuration = entryDuration > 0.0f      ? static_cast<double>(entryDuration)
                          : cfg.noteDuration > 0.0f ? static_cast<double>(cfg.noteDuration)
                                                    : stepDurPpq * kDefaultDurationFraction;
    ev.duration = baseDuration * static_cast<double>(std::clamp(mods.duration, 0.01f, 4.0f));
    ev.channel = (cfg.midiChannel >= 0) ? cfg.midiChannel : static_cast<int16_t>(lane);
    ev.laneIndex = static_cast<int16_t>(lane);
    out.push(ev);
}

void Engine::renderRange(const TransportContext& tc, const GrooveState& state, NoteEventBuffer& out,
                         EmissionEventBuffer* emissions) {
    out.clear();
    if (emissions)
        emissions->clear();

    if (!tc.playing || tc.ppqEnd <= tc.ppqStart)
        return;

    const int laneCount = std::clamp(state.activeLaneCount, 0, kMaxLanes);
    for (int lane = 0; lane < laneCount; ++lane) {
        const auto& cfg = state.lanes[static_cast<size_t>(lane)];
        if (!cfg.active || cfg.cycle.steps <= 0 || cfg.cycle.steps > kMaxSteps || cfg.cycle.subdivision <= 0)
            continue;

        auto ctx = prepareLaneContext(cfg, state, lane, tc);

        if (ctx.cyclePpqLen <= 0.0)
            continue;

        for (int64_t absStep = ctx.firstStep; absStep < ctx.lastStep; ++absStep) {
            double ppq = 0.0;
            double stepDurPpq = 0.0;
            computeStepPpqAndDuration(ctx, cfg, absStep, ppq, stepDurPpq);

            if (ppq < tc.ppqStart - ctx.maxTimingShift || ppq >= tc.ppqEnd + ctx.maxTimingShift)
                continue;
            if (!passesPhraseGating(cfg, state, ctx, ppq))
                continue;

            int64_t cycleStep = computeDriftedCycleStep(cfg, ctx, absStep, ppq);
            EnvelopeMods mods = computeEnvelopeMods(cfg, state, ppq, tc.ppqPerBar());

            // M034 S01: bar-gated fill activation. Derived from the absolute PPQ
            // bar index (never accumulated) so it is deterministic and RT-safe.
            // A manual-fill pulse forces every bar in this render to be a fill
            // bar, independent of fillEveryNBars.
            bool isFillBar = state.fillManualTrigger;
            if (!isFillBar && cfg.fillEveryNBars > 0) {
                double ppqPerBar = tc.ppqPerBar();
                if (ppqPerBar > 0.0) {
                    int64_t barIndex = static_cast<int64_t>(std::floor(ppq / ppqPerBar));
                    isFillBar = (barIndex % cfg.fillEveryNBars) == 0;
                }
            }

            bool isPatternStep = ctx.pattern[static_cast<size_t>(cycleStep)];
            bool isAnchor = cfg.constraints.anchorSteps.steps[static_cast<size_t>(cycleStep)] > 0.0f;
            StepOutcome outcome =
                classifyStep(cfg, state, absStep, cycleStep, isPatternStep, isAnchor, mods, ctx.stepsInCycle, isFillBar,
                             laneStepWeights(cfg, ctx, static_cast<int>(cycleStep)), phraseFillWeightAt(cfg, ctx, ppq));

            // Post-timing-shift onset for the audible note. A Drop never fires,
            // so it has no shifted onset — the display shows it at its grid ppq.
            // Fired outcomes carry the swing/syncopation/micro-timing/humanize/
            // offset-shifted ppq so the desk "played" timeline lands the dot
            // where the note actually sounds. Computed here (before recording)
            // so the emission carries the shifted onset; buildNoteEvent below
            // reuses the same value, keeping NoteEvent output byte-identical.
            bool willFire = (outcome != StepOutcome::Drop && outcome != StepOutcome::Silent);
            double shiftedPpq = ppq;
            if (willFire)
                shiftedPpq = applyTimingShifts(cfg, tc, state, ppq, stepDurPpq, absStep, cycleStep, mods.humanize,
                                               ctx.stepsInCycle);

            // Record classification for the display, but only for steps whose
            // pre-timing-shift ppq falls inside the current render window —
            // otherwise the outer safety margin double-counts across block
            // boundaries. Silent (off-pattern, no fire) is never recorded.
            if (emissions != nullptr && outcome != StepOutcome::Silent && ppq >= tc.ppqStart && ppq < tc.ppqEnd) {
                EmissionEvent ee{};
                ee.ppqPosition = ppq;
                ee.shiftedPpqPosition = shiftedPpq;
                ee.cycleStep = static_cast<int16_t>(cycleStep);
                ee.laneIndex = static_cast<int16_t>(lane);
                ee.kind = static_cast<uint8_t>(outcome);
                emissions->push(ee);
            }

            if (!willFire)
                continue;

            bool mutatedToGhost = (outcome == StepOutcome::Ghost);
            float vel = computeStepVelocity(cfg, state, absStep, cycleStep, mods, mutatedToGhost);
            ppq = shiftedPpq;
            if (ppq < tc.ppqStart || ppq >= tc.ppqEnd)
                continue;

            buildNoteEvent(out, cfg, lane, ppq, vel, stepDurPpq, mods, absStep);
        }
    }
}

} // namespace poly
