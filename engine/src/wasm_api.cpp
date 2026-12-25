// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2024-2026 Jim Kennedy
#include "poly/wasm_api.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "poly/constraint.h"
#include "poly/engine.h"
#include "poly/euclidean.h"
#include "poly/fitter.h"
#include "poly/groove_spec.h"
#include "poly/macro.h"
#include "poly/midi_reader.h"
#include "poly/piece.h"
#include "poly/piece_json.h"
#include "poly/presets.h"
#include "poly/sanitize.h"
#include "poly/scene.h"
#include "poly/types.h"

namespace {

static constexpr int kFieldsPerEvent = 6;
// M045 S01 T01: layout of poly_emission_buffer per emission.
// [0]=ppqPosition (grid), [1]=laneIndex, [2]=cycleStep,
// [3]=kind (0=Base,1=Ghost,2=Add,3=Drop),
// [4]=shiftedPpqPosition (post-timing-shift onset; == [0] for Drop). Consumed by
// the desk "played" timeline so a syncopated/delayed hit shows where it sounds.
static constexpr int kFieldsPerEmission = 5;

struct Context {
    poly::Engine engine;
    poly::SceneState scenes{};
    // M044 S07: Scene chain runtime state, mirrors PolyProcessor::setActive
    // chainState_.reset() init. Advances at bar boundaries during poly_render
    // when scenes.chain.enabled && scenes.chain.entryCount > 0.
    poly::SceneChainState chainState{};
    // central-africa M006/S02: Fill Now. Set by poly_trigger_manual_fill and
    // consumed by the next poly_render, so the fill covers exactly one render
    // pass, as the plugin's kFillManualTrigger latch does.
    bool manualFillPending = false;
    poly::NoteEventBuffer eventBuffer{};
    poly::EmissionEventBuffer emissionBuffer{};
    std::array<double, poly::kMaxEventsPerBlock * kFieldsPerEvent> flatEvents{};
    std::array<double, poly::kMaxEmissionsPerBlock * kFieldsPerEmission> flatEmissions{};
    // M035 S03 T01: per-lane pre-import snapshots backing poly_revert_import.
    // poly_import_midi captures the target lane here (on the selected scene)
    // immediately before overwriting it, but only retains the snapshot when the
    // import succeeds — a rejected drop leaves no stale snapshot to revert into.
    // Keyed by lane index so the export stays {lane}-only.
    std::array<poly::LaneSnapshot, poly::kMaxLanes> importSnapshots{};
    // groove-spec M002/S01: the groove the last loaded spec replaced, and what that
    // load said. The page reads the text through pointers into `spec`.
    poly::SpecUndo specUndo{};
    poly::SpecOutcome spec{};
    // groove-spec-v2 M003/S01: the piece, shared with a context it is copied to.
    poly::LoadedPiece piece;
    std::string pieceText;

    const poly::SpecRefusal* refusal(int index) const {
        if (index < 0 || static_cast<size_t>(index) >= spec.refusals.size())
            return nullptr;
        return &spec.refusals[static_cast<size_t>(index)];
    }
    // Going back past a preset would discard the preset, not the spec.
    void endSpecUndoIn(int scene) {
        if (specUndo.scene == scene)
            specUndo.scene = -1;
    }

    // Scratch buffer used by readState() to hand out an interpolated GrooveState
    // view under SceneSelect::Morph. Owning it on the Context keeps returned
    // pointers (e.g. poly_lane_micro_timing_ptr) valid for the JS caller's
    // synchronous read window.
    poly::GrooveState interpBuf{};

    // Edits always target A or B directly (Morph selection routes to A) —
    // matches the VST plugin's behavior in applyCoreParam().
    poly::GrooveState& state() { return scenes.select == poly::SceneSelect::B ? scenes.sceneB : scenes.sceneA; }
    const poly::GrooveState& state() const {
        return scenes.select == poly::SceneSelect::B ? scenes.sceneB : scenes.sceneA;
    }

    // Reads: under SceneSelect::Morph, materialize the interpolated snapshot of
    // A and B into interpBuf and return it. Otherwise route to the selected
    // scene. This makes every read accessor (lane fields, macros, patterns,
    // envelopes, seed) respect Morph, so the JS host's syncStateFromWasm() sees
    // the same interpolated lanes that poly_render emits — fixing the M044 S06
    // bug where the modal's audio path picked samples by scene A's lane notes
    // regardless of morph amount. Returns non-const because the pointer
    // accessors (micro-timing, accents, cells) publish raw float*/int* into
    // the buffer; JS never writes back through them.
    poly::GrooveState& readState() {
        if (scenes.select == poly::SceneSelect::Morph) {
            interpBuf = poly::interpolateGrooveState(scenes.sceneA, scenes.sceneB, scenes.morphAmount);
            return interpBuf;
        }
        return state();
    }
};

poly::SceneSelect sceneFromInt(int v) {
    switch (v) {
    case 1:
        return poly::SceneSelect::B;
    case 2:
        return poly::SceneSelect::Morph;
    default:
        return poly::SceneSelect::A;
    }
}

// The notes the scenes, the chain and the macros give.
void renderScenes(Context& c, const poly::TransportContext& tc) {
    // M044 S07: Scene chain override. When enabled, advance the chain state
    // machine at bar boundaries (mirrors the chainState_.update() call in
    // PolyProcessor::process) and let it drive scenes.select for this block,
    // so subsequent readState()/render see the scene the chain picked
    // (A, B, or Morph) rather than the manual pick.
    if (c.scenes.chain.enabled && c.scenes.chain.entryCount > 0) {
        if (tc.jumped)
            c.chainState.reset();
        c.scenes.select = c.chainState.update(c.scenes.chain, tc.ppqStart);
    }

    // M043 S14 T02: when Morph is selected, render an interpolated snapshot of
    // both scenes rather than falling back to scene A. Mirrors the plugin's
    // PolyProcessor::process() Morph branch so the audible playback and the
    // eventual VST render agree on what Morph means.
    // M043 S15 T01: resolve macros + constraints before rendering, matching
    // the resolveMacros/resolveConstraints call in PolyProcessor::process.
    // Preset-baked macros (complexity/density/etc.) only affect output through
    // resolveMacros; without this, moving a macro slider or loading a preset
    // with non-default macro values changes nothing on the site's Play or
    // Try It surfaces.
    // readState() already handles the Morph interpolation; poly_render used to
    // duplicate the branch, kept in sync manually. Route through readState() so
    // there is a single source of truth.
    const poly::GrooveState& base = c.readState();
    poly::GrooveState resolved = poly::resolveConstraints(base, poly::resolveMacros(base));
    resolved.fillManualTrigger = c.manualFillPending;
    c.manualFillPending = false;
    c.engine.renderRange(tc, resolved, c.eventBuffer, &c.emissionBuffer);
}

enum class LaneFieldInt {
    MidiNote,
    MidiChannel,
    HitCount,
    Rotation,
    BaseVelocity,
    GhostFloor,
    Active,
    Subdivision,
    CycleSteps,
    KotekanSource,
    Timeline,
    EnvelopeCount,
    CellCount,
    // M002 S01: appended, never inserted -- the JS side addresses these by
    // numeric index, so inserting would silently re-point every field after it.
    KotekanMode,
    KotekanOverlap,
    // central-africa M006/S02: appended for the same reason.
    FillEveryNBars,
    SeedLocked,
};

enum class LaneFieldFloat {
    Probability,
    VelocitySpread,
    HumanizeMs,
    SwingAmount,
    NoteDuration,
    PhraseLength,
    PhraseGap,
    PhraseOffset,
    MutationRate,
    DriftRate,
    TimingOffsetMs,
    SyncopationOffset,
    TempoMultiplier,
    EmphasisProb,
};

// A document's text, as the page gives it. Not among the C functions below: MSVC refuses
// one of those that returns a C++ type.
std::string_view documentAt(const uint8_t* data, int size) {
    if (!data || size <= 0)
        return {};
    return {reinterpret_cast<const char*>(data), static_cast<size_t>(size)};
}

} // namespace

extern "C" {

PolyContext poly_create() {
    auto* c = new Context(); // ownership-transfer
    // Both scenes seeded to the default init preset. Independent so that a
    // preset applied to one scene never spills into the other. Selection
    // starts at A to match legacy single-scene behavior.
    c->scenes.sceneA = poly::makeFactoryPreset(0);
    c->scenes.sceneB = poly::makeFactoryPreset(0);
    c->scenes.select = poly::SceneSelect::A;
    return c;
}

void poly_destroy(PolyContext ctx) {
    delete static_cast<Context*>(ctx);
}

int poly_preset_count() {
    return poly::kFactoryPresetCount;
}

const char* poly_preset_name(int index) {
    if (index < 0 || index >= poly::kFactoryPresetCount)
        return "";
    return poly::getFactoryPresetInfo(index).name;
}

const char* poly_preset_description(int index) {
    if (index < 0 || index >= poly::kFactoryPresetCount)
        return "";
    return poly::getFactoryPresetInfo(index).description;
}

void poly_load_preset(PolyContext ctx, int index) {
    auto* c = static_cast<Context*>(ctx);
    if (index < 0 || index >= poly::kFactoryPresetCount)
        return;
    c->state() = poly::makeFactoryPreset(index);
    c->endSpecUndoIn(c->scenes.select == poly::SceneSelect::B ? 1 : 0);
}

int poly_render(PolyContext ctx, double ppqStart, double ppqEnd, double tempo, double sampleRate, int blockSize,
                int playing, int looping, double loopStartPpq, double loopEndPpq, int jumped) {
    auto* c = static_cast<Context*>(ctx);
    c->eventBuffer.clear();
    c->emissionBuffer.clear();

    poly::TransportContext tc{};
    tc.ppqStart = ppqStart;
    tc.ppqEnd = ppqEnd;
    tc.tempo = tempo;
    tc.sampleRate = sampleRate;
    tc.blockSize = blockSize;
    tc.playing = (playing != 0);
    tc.looping = (looping != 0);
    tc.jumped = (jumped != 0);
    tc.loopStartPpq = loopStartPpq;
    tc.loopEndPpq = loopEndPpq;

    // groove-spec-v2 M003/S01: a piece is exact as written, with no chain, macro or fill,
    // as in PolyProcessor::process(). It has no emissions.
    const bool playsPiece = c->scenes.piece.chosen && c->piece.piece;
    if (playsPiece) {
        c->manualFillPending = false;
        poly::renderPiece(tc, *c->piece.piece, c->scenes.piece.playback, c->eventBuffer);
    } else {
        renderScenes(*c, tc);
    }

    for (size_t i = 0; i < c->eventBuffer.count; ++i) {
        const auto& e = c->eventBuffer.events[i];
        size_t offset = i * kFieldsPerEvent;
        c->flatEvents[offset + 0] = e.ppqPosition;
        c->flatEvents[offset + 1] = static_cast<double>(e.pitch);
        c->flatEvents[offset + 2] = static_cast<double>(e.velocity);
        c->flatEvents[offset + 3] = e.duration;
        c->flatEvents[offset + 4] = static_cast<double>(e.channel);
        c->flatEvents[offset + 5] = static_cast<double>(e.laneIndex);
    }

    for (size_t i = 0; i < c->emissionBuffer.count; ++i) {
        const auto& ee = c->emissionBuffer.events[i];
        size_t offset = i * kFieldsPerEmission;
        c->flatEmissions[offset + 0] = ee.ppqPosition;
        c->flatEmissions[offset + 1] = static_cast<double>(ee.laneIndex);
        c->flatEmissions[offset + 2] = static_cast<double>(ee.cycleStep);
        c->flatEmissions[offset + 3] = static_cast<double>(ee.kind);
        c->flatEmissions[offset + 4] = ee.shiftedPpqPosition;
    }

    return static_cast<int>(c->eventBuffer.count);
}

int poly_event_count(PolyContext ctx) {
    return static_cast<int>(static_cast<Context*>(ctx)->eventBuffer.count);
}

double* poly_event_buffer(PolyContext ctx) {
    return static_cast<Context*>(ctx)->flatEvents.data();
}

int poly_emission_count(PolyContext ctx) {
    return static_cast<int>(static_cast<Context*>(ctx)->emissionBuffer.count);
}

double* poly_emission_buffer(PolyContext ctx) {
    return static_cast<Context*>(ctx)->flatEmissions.data();
}

int poly_emission_fields_per_event() {
    return kFieldsPerEmission;
}

int poly_active_lane_count(PolyContext ctx) {
    return static_cast<Context*>(ctx)->readState().activeLaneCount;
}

double poly_macro_value(PolyContext ctx, int index) {
    auto* c = static_cast<Context*>(ctx);
    const auto& s = c->readState();
    switch (index) {
    case 0:
        return static_cast<double>(s.macros.complexity);
    case 1:
        return static_cast<double>(s.macros.density);
    case 2:
        return static_cast<double>(s.macros.syncopation);
    case 3:
        return static_cast<double>(s.macros.swing);
    case 4:
        return static_cast<double>(s.macros.tension);
    case 5:
        return static_cast<double>(s.macros.humanize);
    default:
        return 0.0;
    }
}

void poly_set_macro(PolyContext ctx, int index, double value) {
    auto* c = static_cast<Context*>(ctx);
    auto v = static_cast<float>(value);
    switch (index) {
    case 0:
        c->state().macros.complexity = v;
        break;
    case 1:
        c->state().macros.density = v;
        break;
    case 2:
        c->state().macros.syncopation = v;
        break;
    case 3:
        c->state().macros.swing = v;
        break;
    case 4:
        c->state().macros.tension = v;
        break;
    case 5:
        c->state().macros.humanize = v;
        break;
    }
}

void poly_edit_lane_int(PolyContext ctx, int lane, int field, int value) {
    auto* c = static_cast<Context*>(ctx);
    if (lane < 0 || lane >= poly::kMaxLanes)
        return;
    auto& cfg = c->state().lanes[static_cast<size_t>(lane)];

    switch (static_cast<LaneFieldInt>(field)) {
    case LaneFieldInt::MidiNote:
        cfg.midiNote = static_cast<int16_t>(std::clamp(value, 0, 127));
        break;
    case LaneFieldInt::MidiChannel:
        cfg.midiChannel = static_cast<int16_t>(std::clamp(value, -1, 15));
        break;
    case LaneFieldInt::HitCount:
        cfg.hitCount = std::clamp(value, 0, cfg.cycle.steps);
        break;
    case LaneFieldInt::Rotation:
        cfg.rotation = ((value % cfg.cycle.steps) + cfg.cycle.steps) % cfg.cycle.steps;
        break;
    case LaneFieldInt::BaseVelocity:
        cfg.baseVelocity = static_cast<uint8_t>(std::clamp(value, 0, 127));
        break;
    case LaneFieldInt::GhostFloor:
        cfg.ghostFloor = static_cast<uint8_t>(std::clamp(value, 0, 127));
        break;
    case LaneFieldInt::Active:
        cfg.active = (value != 0);
        break;
    case LaneFieldInt::Subdivision:
        cfg.cycle.subdivision = std::clamp(value, 1, 16);
        break;
    case LaneFieldInt::CycleSteps:
        cfg.cycle.steps = std::clamp(value, 1, poly::kMaxSteps);
        cfg.hitCount = std::min(cfg.hitCount, cfg.cycle.steps);
        break;
    case LaneFieldInt::KotekanSource:
        cfg.kotekanSourceLane = std::clamp(value, -1, poly::kMaxLanes - 1);
        break;
    case LaneFieldInt::KotekanMode:
        cfg.kotekanMode =
            static_cast<poly::KotekanMode>(std::clamp(value, 0, static_cast<int>(poly::KotekanMode::Empat)));
        break;
    case LaneFieldInt::KotekanOverlap:
        cfg.kotekanOverlap = std::clamp(value, 0, cfg.cycle.steps > 0 ? cfg.cycle.steps : 0);
        break;
    case LaneFieldInt::FillEveryNBars:
        cfg.fillEveryNBars = std::clamp(value, 0, 1024);
        break;
    case LaneFieldInt::SeedLocked: {
        // Mirrors processor.cpp kCoreSeedLock: the false->true edge captures
        // the current global seed, so a later reroll leaves this lane as it is.
        // Unlock keeps laneSeed; it only applies while seedLocked is true.
        const bool next = (value != 0);
        if (next && !cfg.seedLocked)
            cfg.laneSeed = c->state().seed;
        cfg.seedLocked = next;
        break;
    }
    case LaneFieldInt::Timeline:
        cfg.timeline = (value != 0);
        break;
    case LaneFieldInt::EnvelopeCount:
        cfg.envelopeCount = std::clamp(value, 0, poly::kMaxEnvelopesPerLane);
        break;
    case LaneFieldInt::CellCount:
        cfg.cellCount = std::clamp(value, 0, poly::kMaxSteps);
        break;
    }
    poly::sanitizeGrooveState(c->state());
}

void poly_edit_lane_float(PolyContext ctx, int lane, int field, double value) {
    auto* c = static_cast<Context*>(ctx);
    if (lane < 0 || lane >= poly::kMaxLanes)
        return;
    auto& cfg = c->state().lanes[static_cast<size_t>(lane)];
    auto v = static_cast<float>(value);

    switch (static_cast<LaneFieldFloat>(field)) {
    case LaneFieldFloat::Probability:
        cfg.probability = std::clamp(v, 0.0f, 1.0f);
        break;
    case LaneFieldFloat::VelocitySpread:
        cfg.velocitySpread = std::clamp(v, 0.0f, 1.0f);
        break;
    case LaneFieldFloat::HumanizeMs:
        cfg.humanizeMs = std::clamp(v, 0.0f, 50.0f);
        break;
    case LaneFieldFloat::SwingAmount:
        cfg.swingAmount = std::clamp(v, 0.0f, 1.0f);
        break;
    case LaneFieldFloat::NoteDuration:
        cfg.noteDuration = std::clamp(v, 0.0f, 4.0f);
        break;
    case LaneFieldFloat::PhraseLength:
        cfg.phraseLength = std::clamp(v, 0.0f, 64.0f);
        break;
    case LaneFieldFloat::PhraseGap:
        cfg.phraseGap = std::clamp(v, 0.0f, 64.0f);
        break;
    case LaneFieldFloat::PhraseOffset:
        cfg.phraseOffset = std::clamp(v, 0.0f, 64.0f);
        break;
    case LaneFieldFloat::MutationRate:
        cfg.mutationRate = std::clamp(v, 0.0f, 1.0f);
        break;
    case LaneFieldFloat::DriftRate:
        cfg.driftRate = std::clamp(v, -4.0f, 4.0f);
        break;
    case LaneFieldFloat::TimingOffsetMs:
        cfg.timingOffsetMs = std::clamp(v, -20.0f, 20.0f);
        break;
    case LaneFieldFloat::SyncopationOffset:
        cfg.syncopationOffset = std::clamp(v, 0.0f, 1.0f);
        break;
    case LaneFieldFloat::TempoMultiplier:
        cfg.tempoMultiplier = std::clamp(v, 0.25f, 4.0f);
        break;
    case LaneFieldFloat::EmphasisProb:
        cfg.emphasisProb = std::clamp(v, 0.0f, 1.0f);
        break;
    }
    poly::sanitizeGrooveState(c->state());
}

int poly_lane_int(PolyContext ctx, int lane, int field) {
    auto* c = static_cast<Context*>(ctx);
    if (lane < 0 || lane >= poly::kMaxLanes)
        return 0;
    const auto& cfg = c->readState().lanes[static_cast<size_t>(lane)];

    switch (static_cast<LaneFieldInt>(field)) {
    case LaneFieldInt::MidiNote:
        return cfg.midiNote;
    case LaneFieldInt::MidiChannel:
        return cfg.midiChannel;
    case LaneFieldInt::HitCount:
        return cfg.hitCount;
    case LaneFieldInt::Rotation:
        return cfg.rotation;
    case LaneFieldInt::BaseVelocity:
        return cfg.baseVelocity;
    case LaneFieldInt::GhostFloor:
        return cfg.ghostFloor;
    case LaneFieldInt::Active:
        return cfg.active ? 1 : 0;
    case LaneFieldInt::Subdivision:
        return cfg.cycle.subdivision;
    case LaneFieldInt::CycleSteps:
        return cfg.cycle.steps;
    case LaneFieldInt::KotekanSource:
        return cfg.kotekanSourceLane;
    case LaneFieldInt::KotekanMode:
        return static_cast<int>(cfg.kotekanMode);
    case LaneFieldInt::KotekanOverlap:
        return cfg.kotekanOverlap;
    case LaneFieldInt::FillEveryNBars:
        return cfg.fillEveryNBars;
    case LaneFieldInt::SeedLocked:
        return cfg.seedLocked ? 1 : 0;
    case LaneFieldInt::Timeline:
        return cfg.timeline ? 1 : 0;
    case LaneFieldInt::EnvelopeCount:
        return cfg.envelopeCount;
    case LaneFieldInt::CellCount:
        return cfg.cellCount;
    }
    return 0;
}

double poly_lane_float(PolyContext ctx, int lane, int field) {
    auto* c = static_cast<Context*>(ctx);
    if (lane < 0 || lane >= poly::kMaxLanes)
        return 0.0;
    const auto& cfg = c->readState().lanes[static_cast<size_t>(lane)];

    switch (static_cast<LaneFieldFloat>(field)) {
    case LaneFieldFloat::Probability:
        return static_cast<double>(cfg.probability);
    case LaneFieldFloat::VelocitySpread:
        return static_cast<double>(cfg.velocitySpread);
    case LaneFieldFloat::HumanizeMs:
        return static_cast<double>(cfg.humanizeMs);
    case LaneFieldFloat::SwingAmount:
        return static_cast<double>(cfg.swingAmount);
    case LaneFieldFloat::NoteDuration:
        return static_cast<double>(cfg.noteDuration);
    case LaneFieldFloat::PhraseLength:
        return static_cast<double>(cfg.phraseLength);
    case LaneFieldFloat::PhraseGap:
        return static_cast<double>(cfg.phraseGap);
    case LaneFieldFloat::PhraseOffset:
        return static_cast<double>(cfg.phraseOffset);
    case LaneFieldFloat::MutationRate:
        return static_cast<double>(cfg.mutationRate);
    case LaneFieldFloat::DriftRate:
        return static_cast<double>(cfg.driftRate);
    case LaneFieldFloat::TimingOffsetMs:
        return static_cast<double>(cfg.timingOffsetMs);
    case LaneFieldFloat::SyncopationOffset:
        return static_cast<double>(cfg.syncopationOffset);
    case LaneFieldFloat::TempoMultiplier:
        return static_cast<double>(cfg.tempoMultiplier);
    case LaneFieldFloat::EmphasisProb:
        return static_cast<double>(cfg.emphasisProb);
    }
    return 0.0;
}

int poly_lane_pattern(PolyContext ctx, int lane, int* out, int maxLen) {
    auto* c = static_cast<Context*>(ctx);
    if (lane < 0 || lane >= poly::kMaxLanes || !out || maxLen <= 0)
        return 0;
    const auto& cfg = c->readState().lanes[static_cast<size_t>(lane)];
    std::array<bool, poly::kMaxSteps> pattern{};
    poly::euclidean(cfg.hitCount, cfg.cycle.steps, cfg.rotation, pattern);
    int len = std::min(cfg.cycle.steps, maxLen);
    for (int i = 0; i < len; ++i)
        out[i] = pattern[static_cast<size_t>(i)] ? 1 : 0;
    return len;
}

float* poly_lane_micro_timing_ptr(PolyContext ctx, int lane) {
    auto* c = static_cast<Context*>(ctx);
    if (lane < 0 || lane >= poly::kMaxLanes)
        return nullptr;
    return c->readState().lanes[static_cast<size_t>(lane)].microTimingMs.data();
}

float* poly_lane_accents_ptr(PolyContext ctx, int lane) {
    auto* c = static_cast<Context*>(ctx);
    if (lane < 0 || lane >= poly::kMaxLanes)
        return nullptr;
    return c->readState().lanes[static_cast<size_t>(lane)].accents.steps.data();
}

int* poly_lane_cells_ptr(PolyContext ctx, int lane) {
    auto* c = static_cast<Context*>(ctx);
    if (lane < 0 || lane >= poly::kMaxLanes)
        return nullptr;
    return c->readState().lanes[static_cast<size_t>(lane)].cellSizes.data();
}

int poly_lane_fixed_pattern(PolyContext ctx, int lane, int* out, int maxLen) {
    auto* c = static_cast<Context*>(ctx);
    if (lane < 0 || lane >= poly::kMaxLanes || !out || maxLen <= 0)
        return 0;
    const auto& cfg = c->readState().lanes[static_cast<size_t>(lane)];
    int len = cfg.fixedPatternLength > 0 ? cfg.fixedPatternLength : cfg.cycle.steps;
    len = std::min(len, maxLen);
    for (int i = 0; i < len; ++i)
        out[i] = cfg.fixedPattern[static_cast<size_t>(i)] ? 1 : 0;
    return len;
}

int poly_lane_envelope_count(PolyContext ctx, int lane) {
    auto* c = static_cast<Context*>(ctx);
    if (lane < 0 || lane >= poly::kMaxLanes)
        return 0;
    return c->readState().lanes[static_cast<size_t>(lane)].envelopeCount;
}

int poly_lane_envelope_active(PolyContext ctx, int lane, int index) {
    auto* c = static_cast<Context*>(ctx);
    if (lane < 0 || lane >= poly::kMaxLanes || index < 0 || index >= poly::kMaxEnvelopesPerLane)
        return 0;
    return c->readState().lanes[static_cast<size_t>(lane)].envelopes[static_cast<size_t>(index)].active ? 1 : 0;
}

int poly_lane_envelope_target(PolyContext ctx, int lane, int index) {
    auto* c = static_cast<Context*>(ctx);
    if (lane < 0 || lane >= poly::kMaxLanes || index < 0 || index >= poly::kMaxEnvelopesPerLane)
        return 0;
    return static_cast<int>(
        c->readState().lanes[static_cast<size_t>(lane)].envelopes[static_cast<size_t>(index)].envelope.target);
}

float poly_lane_envelope_period(PolyContext ctx, int lane, int index) {
    auto* c = static_cast<Context*>(ctx);
    if (lane < 0 || lane >= poly::kMaxLanes || index < 0 || index >= poly::kMaxEnvelopesPerLane)
        return 0.0f;
    return c->readState().lanes[static_cast<size_t>(lane)].envelopes[static_cast<size_t>(index)].envelope.periodBars;
}

float poly_lane_envelope_depth(PolyContext ctx, int lane, int index) {
    auto* c = static_cast<Context*>(ctx);
    if (lane < 0 || lane >= poly::kMaxLanes || index < 0 || index >= poly::kMaxEnvelopesPerLane)
        return 0.0f;
    return c->readState().lanes[static_cast<size_t>(lane)].envelopes[static_cast<size_t>(index)].envelope.depth;
}

int poly_import_midi(PolyContext ctx, int lane, const uint8_t* data, int size) {
    auto* c = static_cast<Context*>(ctx);
    if (lane < 0 || lane >= poly::kMaxLanes || !data || size <= 0)
        return 0;
    auto& cfg = c->state().lanes[static_cast<size_t>(lane)];
    // Snapshot the pre-import lane so a revert can atomically restore it. Taken
    // before importMidiToLane mutates cfg; only retained on success so a
    // rejected drop leaves no stale snapshot (S03 must-have 6, Decision D039).
    const poly::LaneSnapshot before = poly::captureLaneSnapshot(cfg);
    const bool ok = poly::importMidiToLane(data, static_cast<size_t>(size), cfg);
    if (ok) {
        c->importSnapshots[static_cast<size_t>(lane)] = before;
        poly::sanitizeGrooveState(c->state());
    }
    return ok ? 1 : 0;
}

// M035 S03 T01: revert the most recent successful import on `lane`, restoring
// the LaneConfig captured by poly_import_midi. Returns 1 when a snapshot was
// restored, 0 when the lane index is out of range or there is nothing to revert
// (no prior import, or already reverted) — a safe no-op mirroring the S02
// unknown-message-drop contract. The symmetric partner of poly_import_midi that
// the web preview's revertImport action routes to; payload is {lane} only.
int poly_revert_import(PolyContext ctx, int lane) {
    auto* c = static_cast<Context*>(ctx);
    if (lane < 0 || lane >= poly::kMaxLanes)
        return 0;
    auto& cfg = c->state().lanes[static_cast<size_t>(lane)];
    const bool reverted = poly::revertLaneFromSnapshot(cfg, c->importSnapshots[static_cast<size_t>(lane)]);
    if (reverted)
        poly::sanitizeGrooveState(c->state());
    return reverted ? 1 : 0;
}

void poly_action_set_euclid(PolyContext ctx, int lane, int steps, int hits, int rotation) {
    auto* c = static_cast<Context*>(ctx);
    if (lane < 0 || lane >= poly::kMaxLanes)
        return;
    auto& cfg = c->state().lanes[static_cast<size_t>(lane)];
    if (steps > 0)
        cfg.cycle.steps = std::clamp(steps, 1, poly::kMaxSteps);
    if (hits >= 0)
        cfg.hitCount = std::clamp(hits, 0, cfg.cycle.steps);
    cfg.rotation = ((rotation % cfg.cycle.steps) + cfg.cycle.steps) % cfg.cycle.steps;
    poly::sanitizeGrooveState(c->state());
}

void poly_action_toggle_step(PolyContext ctx, int lane, int step) {
    auto* c = static_cast<Context*>(ctx);
    if (lane < 0 || lane >= poly::kMaxLanes)
        return;
    auto& cfg = c->state().lanes[static_cast<size_t>(lane)];
    if (!cfg.timeline || step < 0 || step >= poly::kMaxSteps)
        return;
    cfg.fixedPattern[static_cast<size_t>(step)] = !cfg.fixedPattern[static_cast<size_t>(step)];
}

void poly_action_apply_preset(PolyContext ctx, int index) {
    poly_load_preset(ctx, index);
}

// M043 S14 T01: scene-aware preset apply. Writes the preset to the requested
// scene (0 = A, 1 = B) without disturbing the other scene or the current
// selection. `targetScene` values other than 0/1 fall back to the currently
// selected scene, and Morph selection is treated as A (Morph is a render-time
// blend, not a writable scene).
void poly_action_apply_preset_to_scene(PolyContext ctx, int index, int targetScene) {
    auto* c = static_cast<Context*>(ctx);
    if (index < 0 || index >= poly::kFactoryPresetCount)
        return;
    poly::GrooveState& dest = (targetScene == 1)   ? c->scenes.sceneB
                              : (targetScene == 0) ? c->scenes.sceneA
                                                   : c->state();
    dest = poly::makeFactoryPreset(index);
    c->endSpecUndoIn(&dest == &c->scenes.sceneB ? 1 : 0);
}

// M043 S14 T01: JS-side scene selection reaches the engine so subsequent
// edits, renders and preset loads target the correct scene. Accepts the
// SceneSelect ordinal (0 = A, 1 = B, 2 = Morph).
void poly_action_select_scene(PolyContext ctx, int sceneSelect) {
    auto* c = static_cast<Context*>(ctx);
    c->scenes.select = sceneFromInt(sceneSelect);
}

int poly_scene_select(PolyContext ctx) {
    return static_cast<int>(static_cast<Context*>(ctx)->scenes.select);
}

// M043 S14 T02: morph amount push/pull. The plugin exposes this as
// kSceneMorph (see applySceneParameter in the processor); the web bridge
// routes `scene.morph` edits here so Morph-mode playback and dumps
// interpolate against the current UI value, not a stale default.
void poly_set_morph(PolyContext ctx, double amount) {
    auto* c = static_cast<Context*>(ctx);
    c->scenes.morphAmount = std::clamp(static_cast<float>(amount), 0.0f, 1.0f);
}

double poly_morph_amount(PolyContext ctx) {
    return static_cast<double>(static_cast<Context*>(ctx)->scenes.morphAmount);
}

// M043 S14 T02: snapshot the full scene state (both grooves + select + morph
// amount + noteMap + chain config) from src into dst. Used by the JS host to
// seed the Play scratch context from engineCtx so playback renders both
// scenes under Morph while keeping its own fresh Engine RNG state (Engine
// lives on Context, not on scenes, so a fresh Context always starts
// deterministically). Chain runtime state stays with each Context's own
// Engine and is not copied here.
void poly_copy_scenes(PolyContext dst, PolyContext src) {
    if (!dst || !src)
        return;
    auto* d = static_cast<Context*>(dst);
    auto* s = static_cast<Context*>(src);
    d->scenes = s->scenes;
    // Chain runtime state is not part of scenes — reset it so the destination
    // Context (typically the fresh playbackCtx seeded on Play) starts chain
    // execution from bar 0.
    d->chainState.reset();
    d->specUndo.scene = -1; // its way back led to the scenes just overwritten
    d->specUndo.isPiece = false;
}

void poly_action_set_fixed_step(PolyContext ctx, int lane, int step, int on) {
    auto* c = static_cast<Context*>(ctx);
    if (lane < 0 || lane >= poly::kMaxLanes)
        return;
    auto& cfg = c->state().lanes[static_cast<size_t>(lane)];
    if (step < 0 || step >= poly::kMaxSteps)
        return;
    cfg.fixedPattern[static_cast<size_t>(step)] = (on != 0);
}

void poly_action_set_micro_timing(PolyContext ctx, int lane, int step, float ms) {
    auto* c = static_cast<Context*>(ctx);
    if (lane < 0 || lane >= poly::kMaxLanes)
        return;
    auto& cfg = c->state().lanes[static_cast<size_t>(lane)];
    if (step < 0 || step >= poly::kMaxSteps)
        return;
    cfg.microTimingMs[static_cast<size_t>(step)] = std::clamp(ms, -20.0f, 20.0f);
}

void poly_action_set_accent(PolyContext ctx, int lane, int step, float value) {
    auto* c = static_cast<Context*>(ctx);
    if (lane < 0 || lane >= poly::kMaxLanes)
        return;
    auto& cfg = c->state().lanes[static_cast<size_t>(lane)];
    if (step < 0 || step >= poly::kMaxSteps)
        return;
    cfg.accents.steps[static_cast<size_t>(step)] = std::clamp(value, 0.0f, poly::kMaxAccent);
}

void poly_action_set_cells(PolyContext ctx, int lane, const int* cells, int count) {
    auto* c = static_cast<Context*>(ctx);
    if (lane < 0 || lane >= poly::kMaxLanes)
        return;
    auto& cfg = c->state().lanes[static_cast<size_t>(lane)];
    cfg.cellCount = std::clamp(count, 0, poly::kMaxSteps);
    for (int i = 0; i < cfg.cellCount; ++i)
        cfg.cellSizes[static_cast<size_t>(i)] = std::clamp(cells[i], 1, 4);
    poly::sanitizeGrooveState(c->state());
}

void poly_action_clear_cells(PolyContext ctx, int lane) {
    auto* c = static_cast<Context*>(ctx);
    if (lane < 0 || lane >= poly::kMaxLanes)
        return;
    c->state().lanes[static_cast<size_t>(lane)].cellCount = 0;
    poly::sanitizeGrooveState(c->state());
}

void poly_action_set_envelope(PolyContext ctx, int lane, int index, int target, float period, float depth, int active) {
    auto* c = static_cast<Context*>(ctx);
    if (lane < 0 || lane >= poly::kMaxLanes)
        return;
    auto& cfg = c->state().lanes[static_cast<size_t>(lane)];
    if (index < 0 || index >= poly::kMaxEnvelopesPerLane)
        return;
    // E1 fix (M049 S01): if the caller jumps past the current count, mark the
    // intervening gap slots as inactive. EnvelopeAssign{} defaults to
    // active=true / target=Velocity / depth=1.0 / periodBars=4.0, so without
    // this the engine's read loop would accumulate phantom full-depth velocity
    // LFOs from every gap slot the caller never asked to activate.
    for (int i = cfg.envelopeCount; i < index; ++i) {
        auto& gap = cfg.envelopes[static_cast<size_t>(i)];
        gap.envelope = poly::Envelope{};
        gap.active = false;
    }
    auto& ea = cfg.envelopes[static_cast<size_t>(index)];
    ea.envelope.target = static_cast<poly::EnvTarget>(std::clamp(target, 0, 7));
    ea.envelope.periodBars = std::max(0.25f, period);
    ea.envelope.depth = std::clamp(depth, 0.0f, 1.0f);
    ea.active = (active != 0);
    if (index >= cfg.envelopeCount)
        cfg.envelopeCount = index + 1;
}

void poly_action_remove_envelope(PolyContext ctx, int lane, int index) {
    auto* c = static_cast<Context*>(ctx);
    if (lane < 0 || lane >= poly::kMaxLanes)
        return;
    auto& cfg = c->state().lanes[static_cast<size_t>(lane)];
    if (index < 0 || index >= cfg.envelopeCount)
        return;
    for (int i = index; i < cfg.envelopeCount - 1; ++i)
        cfg.envelopes[static_cast<size_t>(i)] = cfg.envelopes[static_cast<size_t>(i + 1)];
    cfg.envelopes[static_cast<size_t>(cfg.envelopeCount - 1)] = {};
    cfg.envelopeCount--;
}

uint64_t poly_seed(PolyContext ctx) {
    return static_cast<Context*>(ctx)->readState().seed;
}

void poly_set_seed(PolyContext ctx, uint64_t seed) {
    static_cast<Context*>(ctx)->state().seed = seed;
}

// central-africa M006/S02: - Lane / + Lane. Mirrors processor.cpp's
// kActiveLaneCount handler on the current scene, clamped to 1..kMaxLanes.
void poly_set_active_lane_count(PolyContext ctx, int count) {
    static_cast<Context*>(ctx)->state().activeLaneCount = std::clamp(count, 1, poly::kMaxLanes);
}

// central-africa M006/S02: Fill Now, for the next render pass only.
void poly_trigger_manual_fill(PolyContext ctx) {
    static_cast<Context*>(ctx)->manualFillPending = true;
}

// --- Scene chain edits (M044 S07) ------------------------------------------
// Mirror the kSceneChain* handlers in PolyProcessor::applyParameter so JS
// chain edits reach the render path. Without these, the modal UI's chain
// state was JS-shadow only and playback ignored it.

void poly_set_chain_enabled(PolyContext ctx, int enabled) {
    auto* c = static_cast<Context*>(ctx);
    bool wasEnabled = c->scenes.chain.enabled;
    c->scenes.chain.enabled = (enabled != 0);
    if (c->scenes.chain.enabled && !wasEnabled)
        c->chainState.reset();
}

int poly_chain_enabled(PolyContext ctx) {
    return static_cast<Context*>(ctx)->scenes.chain.enabled ? 1 : 0;
}

void poly_set_chain_mode(PolyContext ctx, int mode) {
    auto* c = static_cast<Context*>(ctx);
    c->scenes.chain.mode = static_cast<poly::ChainMode>(std::clamp(mode, 0, 2));
}

int poly_chain_mode(PolyContext ctx) {
    return static_cast<int>(static_cast<Context*>(ctx)->scenes.chain.mode);
}

int poly_chain_entry_count(PolyContext ctx) {
    return static_cast<Context*>(ctx)->scenes.chain.entryCount;
}

int poly_chain_add_entry(PolyContext ctx, int scene, int bars) {
    auto* c = static_cast<Context*>(ctx);
    if (c->scenes.chain.entryCount >= poly::kMaxChainEntries)
        return c->scenes.chain.entryCount;
    auto& e = c->scenes.chain.entries[static_cast<size_t>(c->scenes.chain.entryCount)];
    e.scene = sceneFromInt(scene);
    e.bars = std::clamp(bars, 1, 32);
    ++c->scenes.chain.entryCount;
    c->chainState.reset();
    return c->scenes.chain.entryCount;
}

int poly_chain_remove_entry(PolyContext ctx, int index) {
    auto* c = static_cast<Context*>(ctx);
    if (index < 0 || index >= c->scenes.chain.entryCount)
        return c->scenes.chain.entryCount;
    for (int i = index; i < c->scenes.chain.entryCount - 1; ++i)
        c->scenes.chain.entries[static_cast<size_t>(i)] = c->scenes.chain.entries[static_cast<size_t>(i + 1)];
    c->scenes.chain.entries[static_cast<size_t>(c->scenes.chain.entryCount - 1)] = {};
    --c->scenes.chain.entryCount;
    c->chainState.reset();
    return c->scenes.chain.entryCount;
}

void poly_set_chain_entry_scene(PolyContext ctx, int index, int scene) {
    auto* c = static_cast<Context*>(ctx);
    if (index < 0 || index >= c->scenes.chain.entryCount)
        return;
    c->scenes.chain.entries[static_cast<size_t>(index)].scene = sceneFromInt(scene);
}

void poly_set_chain_entry_bars(PolyContext ctx, int index, int bars) {
    auto* c = static_cast<Context*>(ctx);
    if (index < 0 || index >= c->scenes.chain.entryCount)
        return;
    c->scenes.chain.entries[static_cast<size_t>(index)].bars = std::clamp(bars, 1, 32);
}

int poly_chain_entry_scene(PolyContext ctx, int index) {
    auto* c = static_cast<Context*>(ctx);
    if (index < 0 || index >= c->scenes.chain.entryCount)
        return 0;
    return static_cast<int>(c->scenes.chain.entries[static_cast<size_t>(index)].scene);
}

int poly_chain_entry_bars(PolyContext ctx, int index) {
    auto* c = static_cast<Context*>(ctx);
    if (index < 0 || index >= c->scenes.chain.entryCount)
        return 0;
    return c->scenes.chain.entries[static_cast<size_t>(index)].bars;
}

// A document is text from anywhere, so the loader bounds what it costs to read. The
// page must still not copy a huge file into the heap: see poly_spec_max_bytes.
int poly_load_spec(PolyContext ctx, const uint8_t* data, int size) {
    auto* c = static_cast<Context*>(ctx);
    c->spec = poly::loadSpecDocument(c->scenes, c->piece, c->specUndo, documentAt(data, size));
    if (!c->spec.refusals.empty())
        return 0;
    if (c->spec.isPiece)
        return 1;
    // A lane kept from before a .mid was dropped belongs to the groove that is gone.
    c->importSnapshots.fill(poly::LaneSnapshot{});
    return 1;
}

int poly_spec_max_bytes() {
    return static_cast<int>(poly::kMaxSpecBytes);
}

const char* poly_spec_lane_name(PolyContext ctx, int lane) {
    const auto& names = static_cast<Context*>(ctx)->spec.laneNames;
    return lane < 0 || lane >= poly::kMaxLanes ? "" : names[static_cast<size_t>(lane)].c_str();
}

int poly_spec_notice_count(PolyContext ctx) {
    return static_cast<int>(static_cast<Context*>(ctx)->spec.notices.size());
}

const char* poly_spec_notice(PolyContext ctx, int index) {
    if (index < 0 || index >= poly_spec_notice_count(ctx))
        return "";
    return static_cast<Context*>(ctx)->spec.notices[static_cast<size_t>(index)].c_str();
}

int poly_spec_refusal_count(PolyContext ctx) {
    return static_cast<int>(static_cast<Context*>(ctx)->spec.refusals.size());
}

const char* poly_spec_refusal_kind(PolyContext ctx, int index) {
    const auto* refusal = static_cast<Context*>(ctx)->refusal(index);
    return refusal ? refusal->kind.c_str() : "";
}

const char* poly_spec_refusal_reason(PolyContext ctx, int index) {
    const auto* refusal = static_cast<Context*>(ctx)->refusal(index);
    return refusal ? refusal->reason.c_str() : "";
}

const char* poly_spec_refusal_lane(PolyContext ctx, int index) {
    const auto* refusal = static_cast<Context*>(ctx)->refusal(index);
    return refusal ? refusal->lane.c_str() : "";
}

int poly_spec_refusal_line(PolyContext ctx, int index) {
    const auto* refusal = static_cast<Context*>(ctx)->refusal(index);
    return refusal ? static_cast<int>(refusal->line) : 0;
}

int poly_spec_refusal_column(PolyContext ctx, int index) {
    const auto* refusal = static_cast<Context*>(ctx)->refusal(index);
    return refusal ? static_cast<int>(refusal->column) : 0;
}

int poly_spec_undo_scene(PolyContext ctx) {
    return static_cast<Context*>(ctx)->specUndo.scene;
}

int poly_undo_spec(PolyContext ctx) {
    auto* c = static_cast<Context*>(ctx);
    const bool wasPiece = c->specUndo.isPiece;
    if (!poly::undoSpecDocument(c->scenes, c->piece, c->specUndo))
        return 0;
    if (!wasPiece)
        c->importSnapshots.fill(poly::LaneSnapshot{});
    return 1;
}

int poly_piece_loaded(PolyContext ctx) {
    return static_cast<Context*>(ctx)->piece.piece ? 1 : 0;
}

int poly_piece_chosen(PolyContext ctx) {
    return static_cast<Context*>(ctx)->scenes.piece.chosen ? 1 : 0;
}

void poly_choose_piece(PolyContext ctx, int chosen) {
    static_cast<Context*>(ctx)->scenes.piece.chosen = chosen != 0;
}

void poly_set_piece_playback(PolyContext ctx, int startBar, double barPpq, int repeat) {
    auto& scenes = static_cast<Context*>(ctx)->scenes;
    scenes.piece.playback = {startBar, barPpq, repeat != 0};
    poly::sanitizePieceSettings(scenes.piece);
}

void poly_copy_piece(PolyContext dst, PolyContext src) {
    if (!dst || !src)
        return;
    auto* to = static_cast<Context*>(dst);
    const auto* from = static_cast<const Context*>(src);
    to->piece = from->piece;
    to->scenes.piece = from->scenes.piece;
}

int poly_copy_passage(PolyContext ctx, int passage, int scene) {
    auto* c = static_cast<Context*>(ctx);
    if (!poly::copyPassage(c->scenes, c->piece, c->specUndo, passage, scene))
        return 0;
    c->importSnapshots.fill(poly::LaneSnapshot{}); // as in poly_load_spec()
    return 1;
}

const char* poly_piece_json(PolyContext ctx) {
    auto* c = static_cast<Context*>(ctx);
    c->pieceText = poly::pieceToJson(c->piece, "");
    return c->pieceText.c_str();
}

const char* poly_piece_position_json(PolyContext ctx, double songPpq) {
    auto* c = static_cast<Context*>(ctx);
    poly::PiecePosition position;
    if (c->piece.piece)
        position = poly::piecePositionAt(*c->piece.piece, c->scenes.piece.playback, songPpq);
    c->pieceText = poly::piecePositionToJson(position);
    return c->pieceText.c_str();
}

void poly_copy_scene(PolyContext dst, PolyContext src, int scene) {
    if (!dst || !src)
        return;
    auto& to = static_cast<Context*>(dst)->scenes;
    const auto& from = static_cast<Context*>(src)->scenes;
    if (scene == 0)
        to.sceneA = from.sceneA;
    else if (scene == 1)
        to.sceneB = from.sceneB;
}

} // extern "C"
