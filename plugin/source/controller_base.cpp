// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2024-2026 Jim Kennedy
#include "controller_base.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <utility>

#include "pluginterfaces/base/ibstream.h"
#include "pluginterfaces/base/ustring.h"

#include "plugids.h"
#include "poly/offline_render.h"
#include "poly/params_def.h"
#include "poly/piece_json.h"
#include "poly/scene.h"
#include "poly/state_io.h"
#include "poly/types.h"

namespace poly {

static const char* kDefaultLaneNames[] = {"Kick", "Snare", "HH Closed", "HH Open", "Tom Hi", "Tom Lo", "Ride", "Crash"};

namespace {

struct LaneParamDef {
    int offset;
    const char* name;
    const char* units;
    Steinberg::int32 steps;
    double defaultNorm;
};

// defaultNorm values below mirror poly::params::kLaneExprParamRegistry[i].defaultEngine
// after engineToNormExpr. Kept as literal ratios here because ParameterInfo registration
// requires constexpr initializers and the runtime helpers are not constexpr yet.
// If a default changes, update BOTH sites — see M048 S04 followUps for the constexpr path.
static constexpr LaneParamDef kLaneParamDefs[] = {
    {ParamIDs::kProbability, "Probability", "%", 0, 1.0},
    {ParamIDs::kBaseVelocity, "Base Velocity", "", 127, 100.0 / 127.0},
    {ParamIDs::kEmphasisProb, "Emphasis", "%", 0, 0.5},
    {ParamIDs::kGhostFloor, "Ghost Floor", "", 127, 30.0 / 127.0},
    {ParamIDs::kVelocitySpread, "Spread", "%", 0, 0.05},
    {ParamIDs::kSwingAmount, "Swing", "%", 0, 0.0},
    {ParamIDs::kHumanizeMs, "Humanize", "ms", 0, 0.0},
    {ParamIDs::kNoteDuration, "Duration", "beats", 0, 0.0},
    {ParamIDs::kActive, "Active", "", 1, 1.0},
    {ParamIDs::kPhraseLength, "Phrase Len", "bars", 0, 0.0},
    {ParamIDs::kPhraseGap, "Phrase Gap", "bars", 0, 0.0},
    {ParamIDs::kPhraseOffset, "Phrase Ofs", "bars", 0, 0.0},
    {ParamIDs::kMutationRate, "Mutation", "%", 0, 0.0},
    {ParamIDs::kDriftRate, "Drift Rate", "st/bar", 0, 0.5},
    {ParamIDs::kTimingOffset, "Timing Offset", "ms", 0, 0.5},
    {ParamIDs::kKotekanSource, "Kotekan Source", "", 8, 0.0},
};

struct CoreParamDef {
    int offset;
    const char* name;
    const char* units;
    Steinberg::int32 steps;
    double defaultNorm;
};

// See comment above kLaneParamDefs — same constexpr-vs-registry note applies.
static constexpr CoreParamDef kCoreParamDefs[] = {
    {ParamIDs::kCoreSteps, "Steps", "", 63, 3.0 / 63.0},
    {ParamIDs::kCoreSubdivision, "Subdivision", "", 4, 0.5},
    {ParamIDs::kCoreHits, "Hits", "", 64, 4.0 / 64.0},
    {ParamIDs::kCoreRotation, "Rotation", "", 63, 0.0},
    {ParamIDs::kCoreMidiNote, "MIDI Note", "", 127, 36.0 / 127.0},
    {ParamIDs::kCoreCellCount, "Cell Count", "", 64, 0.0},
    {ParamIDs::kCoreTimeline, "Timeline", "", 1, 0.0},
    {ParamIDs::kCoreFixedPatternLen, "Pattern Length", "", 64, 0.0},
    {ParamIDs::kCoreTempoMult, "Tempo Mult", "x", 0, 0.2},
    {ParamIDs::kCoreMidiChannel, "MIDI Channel", "", 16, 0.0},
    {ParamIDs::kCoreFillEveryN, "Fill Every N", "bars", 64, 0.0},
    {ParamIDs::kCoreSeedLock, "Seed Lock", "", 1, 0.0},
    {ParamIDs::kCoreKotekanMode, "Kotekan Mode", "", 2, 0.0},
    {ParamIDs::kCoreKotekanOverlap, "Kotekan Overlap", "steps", 64, 0.0},
};

constexpr std::size_t kMaxLabelBytes = 255; // the most a project keeps of one

bool writeText(Steinberg::IBStream* state, const std::string& text) {
    const auto length = static_cast<Steinberg::int32>(std::min(text.size(), kMaxLabelBytes));
    return state->write(const_cast<Steinberg::int32*>(&length), sizeof(length), nullptr) == Steinberg::kResultOk &&
           (length == 0 || state->write(const_cast<char*>(text.data()), length, nullptr) == Steinberg::kResultOk);
}

bool readBytes(Steinberg::IBStream* state, void* data, std::size_t size) {
    Steinberg::int32 bytesRead = 0;
    return state->read(data, static_cast<Steinberg::int32>(size), &bytesRead) == Steinberg::kResultOk &&
           static_cast<std::size_t>(bytesRead) == size;
}

bool readText(Steinberg::IBStream* state, std::string& text) {
    Steinberg::int32 length = 0;
    if (!readBytes(state, &length, sizeof(length)) || length < 0 || static_cast<std::size_t>(length) > kMaxLabelBytes)
        return false;
    text.resize(static_cast<std::size_t>(length));
    return length == 0 || readBytes(state, text.data(), text.size());
}

// Names for a piece whose own have not been read. Every lane in use needs one.
void nameByNumber(LoadedPiece& held) {
    held.laneNames = {};
    held.passageNames.clear();
    held.passageBarPpq.clear();
    if (!held.piece)
        return;
    int lanes = 0;
    for (int p = 0; p < held.piece->passageCount; ++p) {
        lanes = std::max(lanes, held.piece->passages[static_cast<std::size_t>(p)].activeLaneCount);
        held.passageNames.push_back("Passage " + std::to_string(p + 1));
        held.passageBarPpq.push_back(0.0);
    }
    for (int i = 0; i < std::min(lanes, kMaxLanes); ++i)
        held.laneNames[static_cast<std::size_t>(i)] = "Lane " + std::to_string(i + 1);
}

// A file's name without its ending, as the preview shows it. A project keeps labels of up
// to 255 bytes, so a longer one is cut, never inside a character.
std::string cutLabel(std::string label) {
    if (label.size() > kMaxLabelBytes) {
        std::size_t end = kMaxLabelBytes;
        while (end > 0 && (static_cast<unsigned char>(label[end]) & 0xC0) == 0x80)
            --end;
        label.resize(end);
    }
    return label;
}

std::string specLabel(const std::string& fileName) {
    const std::string label = fileName.substr(0, fileName.rfind('.'));
    return label.empty() ? "Groove spec" : cutLabel(label);
}

} // namespace

void PolyControllerBase::setLaneName(int lane, const std::string& name) {
    if (lane >= 0 && lane < kMaxLanes)
        laneNames_[lane] = name;
}

void PolyControllerBase::resetLaneNames() {
    for (int i = 0; i < kMaxLanes; ++i)
        laneNames_[i] = kDefaultLaneNames[i];
    specNamesShown_ = false;
}

Steinberg::tresult PLUGIN_API PolyControllerBase::initialize(Steinberg::FUnknown* context) {
    auto result = EditControllerEx1::initialize(context);
    if (result != Steinberg::kResultOk)
        return result;

    for (int i = 0; i < kMaxLanes; ++i)
        laneNames_[i] = kDefaultLaneNames[i];

    using namespace Steinberg::Vst;
    using Steinberg::Vst::ParameterInfo;

    addUnit(new Unit(USTRING("Root"), kRootUnitId, // ownership-transfer
                     Steinberg::Vst::kNoParentUnitId));
    for (int lane = 0; lane < kMaxLanes; ++lane) {
        Steinberg::Vst::String128 unitName;
        char ascii[32];
        std::snprintf(ascii, sizeof(ascii), "Lane %d", lane + 1);
        Steinberg::UString(unitName, 128).fromAscii(ascii);
        addUnit(new Unit(unitName, UnitIDs::lane(lane), kRootUnitId));
    }
    addUnit(new Unit(USTRING("Macros"), UnitIDs::kMacros, kRootUnitId));
    addUnit(new Unit(USTRING("Global"), UnitIDs::kGlobal, kRootUnitId));
    addUnit(new Unit(USTRING("Scene"), UnitIDs::kScene, kRootUnitId));
    addUnit(new Unit(USTRING("Output"), UnitIDs::kOutput, kRootUnitId));

    auto registerLaneParams = [this](const auto& defs, auto idFn) {
        using Steinberg::Vst::ParameterInfo;
        for (int lane = 0; lane < kMaxLanes; ++lane) {
            for (const auto& def : defs) {
                ParameterInfo info = {};
                info.id = idFn(lane, def.offset);
                Steinberg::UString(info.title, 128).fromAscii(def.name);
                Steinberg::UString(info.units, 128).fromAscii(def.units);
                info.stepCount = def.steps;
                info.defaultNormalizedValue = def.defaultNorm;
                info.flags = ParameterInfo::kCanAutomate;
                info.unitId = UnitIDs::lane(lane);
                parameters.addParameter(info);
            }
        }
    };
    registerLaneParams(kLaneParamDefs, ParamIDs::laneParam);
    registerLaneParams(kCoreParamDefs, ParamIDs::laneCoreParam);

    auto addParam = [this](Steinberg::Vst::ParamID id, const char* title, const char* units, Steinberg::int32 steps,
                           double defNorm, Steinberg::Vst::UnitID unitId,
                           Steinberg::int32 flags = ParameterInfo::kCanAutomate) {
        ParameterInfo info = {};
        info.id = id;
        Steinberg::UString(info.title, 128).fromAscii(title);
        Steinberg::UString(info.units, 128).fromAscii(units);
        info.stepCount = steps;
        info.defaultNormalizedValue = defNorm;
        info.flags = flags;
        info.unitId = unitId;
        parameters.addParameter(info);
    };

    addParam(ParamIDs::kMacroComplexity, "Complexity", "%", 0, 0.5, UnitIDs::kMacros);
    addParam(ParamIDs::kMacroDensity, "Density", "%", 0, 0.5, UnitIDs::kMacros);
    addParam(ParamIDs::kMacroSyncopation, "Syncopation", "%", 0, 0.0, UnitIDs::kMacros);
    addParam(ParamIDs::kMacroSwing, "Swing", "%", 0, 0.0, UnitIDs::kMacros);
    addParam(ParamIDs::kMacroTension, "Tension", "%", 0, 0.0, UnitIDs::kMacros);
    addParam(ParamIDs::kMacroHumanize, "Humanize", "%", 0, 0.0, UnitIDs::kMacros);

    addParam(ParamIDs::kActiveLaneCount, "Active Lanes", "", 7, 3.0 / 7.0, UnitIDs::kGlobal);
    addParam(ParamIDs::kSeed, "Seed", "", 0, 0.0, UnitIDs::kGlobal);
    // M034 S01: momentary manual-fill trigger (0->1 edge forces a fill bar).
    addParam(ParamIDs::kFillManualTrigger, "Fill Trigger", "", 1, 0.0, UnitIDs::kGlobal);

    registerOutputParameters();

    addParam(ParamIDs::kSelectedLane, "Selected Lane", "", 7, 0.0, UnitIDs::kGlobal, ParameterInfo::kNoFlags);

    addParam(ParamIDs::kTransportPpqOutput, "Transport PPQ", "", 0, 0.0, UnitIDs::kOutput, ParameterInfo::kIsReadOnly);

    addParam(ParamIDs::kSceneSelect, "Select", "", 2, 0.0, UnitIDs::kScene);
    addParam(ParamIDs::kSceneMorph, "Morph", "%", 0, 0.0, UnitIDs::kScene);
    auto* plays = new StringListParameter(USTRING("Plays"), ParamIDs::kPlaysPiece, nullptr, // ownership-transfer
                                          ParameterInfo::kCanAutomate | ParameterInfo::kIsList, UnitIDs::kScene);
    plays->appendString(USTRING("Scenes"));
    plays->appendString(USTRING("Piece"));
    parameters.addParameter(plays);

    addParam(ParamIDs::kChainEnabled, "Chain Enable", "", 1, 0.0, UnitIDs::kScene);
    addParam(ParamIDs::kChainMode, "Chain Mode", "", 2, 0.0, UnitIDs::kScene);
    addParam(ParamIDs::kChainEntryCount, "Chain Length", "", kMaxChainEntries, 0.0, UnitIDs::kScene);

    for (int e = 0; e < kMaxChainEntries; ++e) {
        char title[32];
        std::snprintf(title, sizeof(title), "Chain %d Scene", e + 1);
        addParam(ParamIDs::chainEntryParam(e, ParamIDs::kChainEntryScene), title, "", 2, 0.0, UnitIDs::kScene);
        std::snprintf(title, sizeof(title), "Chain %d Bars", e + 1);
        addParam(ParamIDs::chainEntryParam(e, ParamIDs::kChainEntryBars), title, "bars", 31, 3.0 / 31.0,
                 UnitIDs::kScene);
    }

    addUnit(new Unit(USTRING("Export"), UnitIDs::kExport, kRootUnitId));
    addParam(ParamIDs::kExportTrigger, "Export", "", 1, 0.0, UnitIDs::kExport);
    addParam(ParamIDs::kCaptureLength, "Capture Bars", "bars", 31, 7.0 / 31.0, UnitIDs::kExport);
    addParam(ParamIDs::kCaptureReady, "Capture Ready", "", 0, 0.0, UnitIDs::kExport, ParameterInfo::kIsReadOnly);
    addParam(ParamIDs::kCaptureEventCount, "Capture Events", "", 0, 0.0, UnitIDs::kExport, ParameterInfo::kIsReadOnly);

    return Steinberg::kResultOk;
}

void PolyControllerBase::registerOutputParameters() {
    using namespace Steinberg::Vst;

    auto addParam = [this](Steinberg::Vst::ParamID pid, const char* title, Steinberg::int32 flags) {
        ParameterInfo info = {};
        info.id = pid;
        Steinberg::UString(info.title, 128).fromAscii(title);
        info.flags = flags;
        info.unitId = UnitIDs::kOutput;
        parameters.addParameter(info);
    };

    for (int lane = 0; lane < kMaxLanes; ++lane) {
        char title[32];
        std::snprintf(title, sizeof(title), "Lane %d", lane + 1);
        addParam(ParamIDs::velocityOutput(lane), title, ParameterInfo::kIsReadOnly);
    }
    for (int lane = 0; lane < kMaxLanes; ++lane) {
        char title[32];
        std::snprintf(title, sizeof(title), "L%d Phase", lane + 1);
        addParam(ParamIDs::lanePhaseOutput(lane), title, ParameterInfo::kIsReadOnly);
    }
    for (int lane = 0; lane < kMaxLanes; ++lane) {
        char title[32];
        std::snprintf(title, sizeof(title), "L%d Envelope", lane + 1);
        addParam(ParamIDs::envelopeValueOutput(lane), title, ParameterInfo::kIsReadOnly);
    }
    for (int lane = 0; lane < kMaxLanes; ++lane) {
        char title[32];
        std::snprintf(title, sizeof(title), "L%d Phrase", lane + 1);
        addParam(ParamIDs::phrasePhaseOutput(lane), title, ParameterInfo::kIsReadOnly);
    }
}

void PolyControllerBase::publishActiveScene() {
    // P7 fix (M046 S05 T02): publish the SELECTED scene, not always sceneA.
    // activeScene() branches on cachedState_.select — matches the rest of the
    // controller/UI which reads through this accessor for scene-aware fields.
    // Inverse scaling lives in poly::params::engineToNorm{Expr,Core} (engine/include/poly/params_def.h).
    // Field mapping stays explicit for readability; per-field literal inverse math is gone.
    const auto& gs = activeScene();
    for (int lane = 0; lane < kMaxLanes; ++lane) {
        const auto& cfg = gs.lanes[lane];
        auto expr = [&](int offset, double engine) {
            setParamNormalized(ParamIDs::laneParam(lane, offset),
                               params::engineToNormExpr(static_cast<uint32_t>(offset), engine));
        };
        auto core = [&](int offset, double engine) {
            setParamNormalized(ParamIDs::laneCoreParam(lane, offset),
                               params::engineToNormCore(static_cast<uint32_t>(offset), engine));
        };
        expr(ParamIDs::kProbability, cfg.probability);
        expr(ParamIDs::kBaseVelocity, cfg.baseVelocity);
        expr(ParamIDs::kEmphasisProb, cfg.emphasisProb);
        expr(ParamIDs::kGhostFloor, cfg.ghostFloor);
        expr(ParamIDs::kVelocitySpread, cfg.velocitySpread);
        expr(ParamIDs::kSwingAmount, cfg.swingAmount);
        expr(ParamIDs::kHumanizeMs, cfg.humanizeMs);
        expr(ParamIDs::kNoteDuration, cfg.noteDuration);
        expr(ParamIDs::kActive, cfg.active ? 1.0 : 0.0);
        expr(ParamIDs::kPhraseLength, cfg.phraseLength);
        expr(ParamIDs::kPhraseGap, cfg.phraseGap);
        expr(ParamIDs::kPhraseOffset, cfg.phraseOffset);
        expr(ParamIDs::kMutationRate, cfg.mutationRate);
        expr(ParamIDs::kDriftRate, cfg.driftRate);
        expr(ParamIDs::kTimingOffset, cfg.timingOffsetMs);
        expr(ParamIDs::kKotekanSource, cfg.kotekanSourceLane);

        core(ParamIDs::kCoreSteps, cfg.cycle.steps);
        core(ParamIDs::kCoreSubdivision, cfg.cycle.subdivision);
        core(ParamIDs::kCoreHits, cfg.hitCount);
        core(ParamIDs::kCoreRotation, cfg.rotation);
        core(ParamIDs::kCoreMidiNote, cfg.midiNote);
        core(ParamIDs::kCoreCellCount, cfg.cellCount);
        core(ParamIDs::kCoreTimeline, cfg.timeline ? 1.0 : 0.0);
        core(ParamIDs::kCoreFixedPatternLen, cfg.fixedPatternLength);
        core(ParamIDs::kCoreTempoMult, cfg.tempoMultiplier);
        core(ParamIDs::kCoreMidiChannel, cfg.midiChannel);
        core(ParamIDs::kCoreFillEveryN, cfg.fillEveryNBars);
        core(ParamIDs::kCoreSeedLock, cfg.seedLocked ? 1.0 : 0.0);
        core(ParamIDs::kCoreKotekanMode, static_cast<double>(static_cast<uint8_t>(cfg.kotekanMode)));
        core(ParamIDs::kCoreKotekanOverlap, cfg.kotekanOverlap);
    }

    setParamNormalized(ParamIDs::kMacroComplexity, gs.macros.complexity);
    setParamNormalized(ParamIDs::kMacroDensity, gs.macros.density);
    setParamNormalized(ParamIDs::kMacroSyncopation, gs.macros.syncopation);
    setParamNormalized(ParamIDs::kMacroSwing, gs.macros.swing);
    setParamNormalized(ParamIDs::kMacroTension, gs.macros.tension);
    setParamNormalized(ParamIDs::kMacroHumanize, gs.macros.humanize);
    setParamNormalized(ParamIDs::kActiveLaneCount, (gs.activeLaneCount - 1) / 7.0);
    setParamNormalized(ParamIDs::kSeed, gs.seed / 999999.0);
}

Steinberg::tresult PLUGIN_API PolyControllerBase::setComponentState(Steinberg::IBStream* state) {
    if (!state)
        return Steinberg::kInvalidArgument;

    auto read = [state](void* data, size_t size) -> bool {
        Steinberg::int32 bytesRead = 0;
        return state->read(data, static_cast<Steinberg::int32>(size), &bytesRead) == Steinberg::kResultOk &&
               static_cast<size_t>(bytesRead) == size;
    };

    const auto piece = std::make_shared<Piece>();
    if (!readSceneState(read, cachedState_, piece.get()))
        return Steinberg::kResultFalse;
    specUndo_ = {}; // what it held belongs to the project that has gone
    heldPiece_ = {};
    if (piece->entryCount > 0)
        heldPiece_.piece = piece;
    nameByNumber(heldPiece_); // until setState() reads the names it was saved with
    pieceLabel_ = heldPiece_.piece ? "Piece" : "";
    describePiece();

    publishActiveScene();
    setParamNormalized(ParamIDs::kPlaysPiece, cachedState_.piece.chosen ? 1.0 : 0.0);
    setParamNormalized(ParamIDs::kSceneSelect, static_cast<double>(static_cast<uint8_t>(cachedState_.select)) / 2.0);
    setParamNormalized(ParamIDs::kSceneMorph, static_cast<double>(cachedState_.morphAmount));

    setParamNormalized(ParamIDs::kChainEnabled, cachedState_.chain.enabled ? 1.0 : 0.0);
    setParamNormalized(ParamIDs::kChainMode, static_cast<double>(static_cast<uint8_t>(cachedState_.chain.mode)) / 2.0);
    setParamNormalized(ParamIDs::kChainEntryCount,
                       static_cast<double>(cachedState_.chain.entryCount) / static_cast<double>(kMaxChainEntries));
    for (int e = 0; e < kMaxChainEntries; ++e) {
        const auto& entry = cachedState_.chain.entries[static_cast<size_t>(e)];
        setParamNormalized(ParamIDs::chainEntryParam(e, ParamIDs::kChainEntryScene),
                           static_cast<double>(static_cast<uint8_t>(entry.scene)) / 2.0);
        setParamNormalized(ParamIDs::chainEntryParam(e, ParamIDs::kChainEntryBars),
                           static_cast<double>(entry.bars - 1) / 31.0);
    }

    ++stateGeneration_;

    // Notify the host (JUCE VST3 wrappers hold their own param cache) that internal
    // setParamNormalized calls above changed values, so it re-queries.
    if (componentHandler)
        componentHandler->restartComponent(Steinberg::Vst::kParamValuesChanged);

    return Steinberg::kResultOk;
}

Steinberg::tresult PLUGIN_API PolyControllerBase::getState(Steinberg::IBStream* state) {
    if (!state)
        return Steinberg::kInvalidArgument;

    Steinberg::int32 version = kControllerStateVersion;
    if (state->write(&version, sizeof(version), nullptr) != Steinberg::kResultOk)
        return Steinberg::kResultFalse;

    for (int i = 0; i < kMaxLanes; ++i) {
        auto len = static_cast<Steinberg::int32>(laneNames_[i].size());
        if (state->write(&len, sizeof(len), nullptr) != Steinberg::kResultOk)
            return Steinberg::kResultFalse;
        if (len > 0) {
            if (state->write(laneNames_[i].data(), len, nullptr) != Steinberg::kResultOk)
                return Steinberg::kResultFalse;
        }
    }

    // v2: snapshot every writable param. Restores here (not via setComponentState) so a
    // controller-only setParamNormalized (no process() flush, as pluginval does between
    // save and restore) round-trips faithfully. Read-only params are host-driven outputs
    // and would clobber live state on restore, so skip them.
    Steinberg::int32 paramCount = 0;
    for (Steinberg::int32 i = 0; i < parameters.getParameterCount(); ++i) {
        auto* p = parameters.getParameterByIndex(i);
        if (p && !(p->getInfo().flags & Steinberg::Vst::ParameterInfo::kIsReadOnly))
            ++paramCount;
    }
    if (state->write(&paramCount, sizeof(paramCount), nullptr) != Steinberg::kResultOk)
        return Steinberg::kResultFalse;
    for (Steinberg::int32 i = 0; i < parameters.getParameterCount(); ++i) {
        auto* p = parameters.getParameterByIndex(i);
        if (!p || (p->getInfo().flags & Steinberg::Vst::ParameterInfo::kIsReadOnly))
            continue;
        Steinberg::Vst::ParamID id = p->getInfo().id;
        double value = p->getNormalized();
        if (state->write(&id, sizeof(id), nullptr) != Steinberg::kResultOk)
            return Steinberg::kResultFalse;
        if (state->write(&value, sizeof(value), nullptr) != Steinberg::kResultOk)
            return Steinberg::kResultFalse;
    }

    // v3: per-scene cosmetic preset labels (A then B) so the header restores the
    // last-applied preset name for each scene across project reload
    // (length-prefixed, same shape as lane names).
    for (std::string* label : {&sceneALabel_, &sceneBLabel_}) {
        auto len = static_cast<Steinberg::int32>(label->size());
        if (state->write(&len, sizeof(len), nullptr) != Steinberg::kResultOk)
            return Steinberg::kResultFalse;
        if (len > 0) {
            if (state->write(label->data(), len, nullptr) != Steinberg::kResultOk)
                return Steinberg::kResultFalse;
        }
    }

    // v4: what a person calls the piece and its parts. The processor saves the piece itself.
    if (!writeText(state, pieceLabel_))
        return Steinberg::kResultFalse;
    for (const auto& name : heldPiece_.laneNames)
        if (!writeText(state, name))
            return Steinberg::kResultFalse;
    auto passages = static_cast<Steinberg::int32>(heldPiece_.passageNames.size());
    if (state->write(&passages, sizeof(passages), nullptr) != Steinberg::kResultOk)
        return Steinberg::kResultFalse;
    for (std::size_t i = 0; i < heldPiece_.passageNames.size(); ++i) {
        double bar = heldPiece_.passageBarPpq[i];
        if (!writeText(state, heldPiece_.passageNames[i]) ||
            state->write(&bar, sizeof(bar), nullptr) != Steinberg::kResultOk)
            return Steinberg::kResultFalse;
    }

    return Steinberg::kResultOk;
}

bool PolyControllerBase::readPieceNames(Steinberg::IBStream* state) {
    std::string label;
    LoadedPiece names;
    if (!readText(state, label))
        return false;
    for (auto& name : names.laneNames)
        if (!readText(state, name))
            return false;
    Steinberg::int32 passages = 0;
    const int expected = heldPiece_.piece ? heldPiece_.piece->passageCount : 0;
    if (!readBytes(state, &passages, sizeof(passages)) || passages != expected)
        return false;
    for (Steinberg::int32 i = 0; i < passages; ++i) {
        std::string name;
        double bar = 0.0;
        if (!readText(state, name) || !readBytes(state, &bar, sizeof(bar)) || !(bar >= 0.0 && bar <= 1e6))
            return false;
        names.passageNames.push_back(std::move(name));
        names.passageBarPpq.push_back(bar);
    }
    pieceLabel_ = std::move(label);
    names.piece = heldPiece_.piece;
    heldPiece_ = std::move(names);
    describePiece();
    return true;
}

Steinberg::tresult PLUGIN_API PolyControllerBase::setState(Steinberg::IBStream* state) {
    if (!state)
        return Steinberg::kInvalidArgument;

    Steinberg::int32 version = 0;
    Steinberg::int32 bytesRead = 0;
    if (state->read(&version, sizeof(version), &bytesRead) != Steinberg::kResultOk || bytesRead != sizeof(version))
        return Steinberg::kResultFalse;

    if (version >= 1) {
        for (int i = 0; i < kMaxLanes; ++i) {
            Steinberg::int32 len = 0;
            if (state->read(&len, sizeof(len), &bytesRead) != Steinberg::kResultOk)
                break;
            if (len > 0 && len < 256) {
                laneNames_[i].resize(static_cast<size_t>(len));
                if (state->read(laneNames_[i].data(), len, &bytesRead) != Steinberg::kResultOk)
                    laneNames_[i] = kDefaultLaneNames[i];
            } else {
                laneNames_[i] = kDefaultLaneNames[i];
            }
        }
    }

    if (version >= 2) {
        Steinberg::int32 paramCount = 0;
        if (state->read(&paramCount, sizeof(paramCount), &bytesRead) == Steinberg::kResultOk &&
            bytesRead == sizeof(paramCount) && paramCount >= 0 && paramCount < 4096) {
            for (Steinberg::int32 i = 0; i < paramCount; ++i) {
                Steinberg::Vst::ParamID id = 0;
                double value = 0.0;
                if (state->read(&id, sizeof(id), &bytesRead) != Steinberg::kResultOk || bytesRead != sizeof(id))
                    break;
                if (state->read(&value, sizeof(value), &bytesRead) != Steinberg::kResultOk ||
                    bytesRead != sizeof(value))
                    break;
                setParamNormalized(id, value);
            }
            // Wake the host up: JUCE-based hosts (pluginval, most DAWs) cache param values in
            // their own wrapper and don't observe internal setParamNormalized calls until told
            // to re-query. Without this, pluginval's Plugin state restoration test at strictness 8
            // reads stale values and reports "Param not restored on setStateInformation".
            if (componentHandler)
                componentHandler->restartComponent(Steinberg::Vst::kParamValuesChanged);
        }
    }

    if (version >= 3) {
        for (std::string* label : {&sceneALabel_, &sceneBLabel_}) {
            Steinberg::int32 len = 0;
            if (state->read(&len, sizeof(len), &bytesRead) != Steinberg::kResultOk || bytesRead != sizeof(len) ||
                len < 0 || len >= 256) {
                *label = "Init";
                break;
            }
            if (len > 0) {
                label->resize(static_cast<size_t>(len));
                if (state->read(label->data(), len, &bytesRead) != Steinberg::kResultOk || bytesRead != len)
                    *label = "Init";
            } else {
                *label = "Init";
            }
        }
    }

    // Damaged ones leave the numbered names setComponentState() gave.
    if (version >= 4)
        (void)readPieceNames(state);

    ++stateGeneration_;

    return Steinberg::kResultOk;
}

Steinberg::tresult PLUGIN_API PolyControllerBase::notify(Steinberg::Vst::IMessage* message) {
    if (!message)
        return Steinberg::kInvalidArgument;

    if (Steinberg::FIDStringsEqual(message->getMessageID(), "UISnapshotPtr")) {
        if (auto* attrs = message->getAttributes()) {
            Steinberg::int64 ptr = 0;
            if (attrs->getInt("ptr", ptr) == Steinberg::kResultOk && ptr != 0) {
                uiSnapshot_ = reinterpret_cast<UISnapshot*>(ptr);
            }
        }
        return Steinberg::kResultOk;
    }

    if (Steinberg::FIDStringsEqual(message->getMessageID(), "MidiExportData")) {
        if (auto* attrs = message->getAttributes()) {
            const void* data = nullptr;
            Steinberg::uint32 size = 0;
            if (attrs->getBinary("smf", data, size) == Steinberg::kResultOk && size > 0) {
                auto* bytes = static_cast<const uint8_t*>(data);
                pendingSmfData_.assign(bytes, bytes + size);
                dragSmfCache_ = pendingSmfData_;
            }
        }
        return Steinberg::kResultOk;
    }

    return EditControllerEx1::notify(message);
}

Steinberg::tresult PLUGIN_API PolyControllerBase::disconnect(Steinberg::Vst::IConnectionPoint* other) {
    // P3 (M046 S02): null the cached raw pointer BEFORE tearing down the connection
    // so any late UI thread read observes nullptr rather than a dangling address.
    // The processor owns the underlying UISnapshot storage; a subsequent reconnect
    // will re-publish the pointer via the UISnapshotPtr notify path.
    uiSnapshot_ = nullptr;
    return EditControllerEx1::disconnect(other);
}

void PolyControllerBase::sendNoteMap() {
    if (auto* msg = allocateMessage()) {
        msg->setMessageID("NoteMapUpdate");
        if (auto* attrs = msg->getAttributes()) {
            attrs->setBinary("map", cachedState_.noteMap.map.data(),
                             static_cast<Steinberg::uint32>(sizeof(cachedState_.noteMap.map)));
        }
        sendMessage(msg);
        msg->release();
    }
}

void PolyControllerBase::sendCellSizes(int laneIndex) {
    if (laneIndex < 0 || laneIndex >= kMaxLanes)
        return;
    if (auto* msg = allocateMessage()) {
        msg->setMessageID("CellSizesUpdate");
        if (auto* attrs = msg->getAttributes()) {
            attrs->setInt("lane", laneIndex);
            const auto& scene = activeScene();
            attrs->setBinary("sizes", scene.lanes[laneIndex].cellSizes.data(),
                             static_cast<Steinberg::uint32>(sizeof(scene.lanes[laneIndex].cellSizes)));
        }
        sendMessage(msg);
        msg->release();
    }
}

void PolyControllerBase::sendTimelinePattern(int laneIndex) {
    if (laneIndex < 0 || laneIndex >= kMaxLanes)
        return;
    if (auto* msg = allocateMessage()) {
        msg->setMessageID("TimelinePatternUpdate");
        if (auto* attrs = msg->getAttributes()) {
            const auto& lane = activeScene().lanes[laneIndex];
            attrs->setInt("lane", laneIndex);
            attrs->setInt("patLen", lane.fixedPatternLength);
            attrs->setBinary("pattern", lane.fixedPattern.data(),
                             static_cast<Steinberg::uint32>(sizeof(lane.fixedPattern)));
        }
        sendMessage(msg);
        msg->release();
    }
}

void PolyControllerBase::sendMicroTiming(int laneIndex) {
    if (laneIndex < 0 || laneIndex >= kMaxLanes)
        return;
    if (auto* msg = allocateMessage()) {
        msg->setMessageID("MicroTimingUpdate");
        if (auto* attrs = msg->getAttributes()) {
            attrs->setInt("lane", laneIndex);
            const auto& scene = activeScene();
            attrs->setBinary("timing", scene.lanes[laneIndex].microTimingMs.data(),
                             static_cast<Steinberg::uint32>(sizeof(scene.lanes[laneIndex].microTimingMs)));
        }
        sendMessage(msg);
        msg->release();
    }
}

void PolyControllerBase::sendEnvelopeUpdate(int laneIndex, int envelopeIndex) {
    if (laneIndex < 0 || laneIndex >= kMaxLanes)
        return;
    if (envelopeIndex < 0 || envelopeIndex >= kMaxEnvelopesPerLane)
        return;
    if (auto* msg = allocateMessage()) {
        msg->setMessageID("EnvelopeUpdate");
        if (auto* attrs = msg->getAttributes()) {
            const auto& ea = activeScene().lanes[laneIndex].envelopes[envelopeIndex];
            attrs->setInt("lane", laneIndex);
            attrs->setInt("envIdx", envelopeIndex);
            attrs->setBinary("envelope", &ea.envelope, static_cast<Steinberg::uint32>(sizeof(ea.envelope)));
            attrs->setInt("active", ea.active ? 1 : 0);
        }
        sendMessage(msg);
        msg->release();
    }
}

void PolyControllerBase::sendAccentMask(int laneIndex) {
    if (laneIndex < 0 || laneIndex >= kMaxLanes)
        return;
    if (auto* msg = allocateMessage()) {
        msg->setMessageID("AccentMaskUpdate");
        if (auto* attrs = msg->getAttributes()) {
            attrs->setInt("lane", laneIndex);
            const auto& scene = activeScene();
            attrs->setBinary("accents", scene.lanes[laneIndex].accents.steps.data(),
                             static_cast<Steinberg::uint32>(sizeof(scene.lanes[laneIndex].accents.steps)));
        }
        sendMessage(msg);
        msg->release();
    }
}

void PolyControllerBase::replaceActiveScene(const GrooveState& groove) {
    followPlaysParameter();
    mutableActiveScene() = groove;
    sceneReplaced(cachedState_.select == SceneSelect::B ? 1 : 0);
}

void PolyControllerBase::sceneReplaced(int scene) {
    sendScene(scene);
    publishActiveScene();
    setParamNormalized(ParamIDs::kPlaysPiece, cachedState_.piece.chosen ? 1.0 : 0.0);
    // Values that changed, not edits: an edit would reach the audio thread again in a later
    // block, and could be recorded as automation.
    if (componentHandler)
        componentHandler->restartComponent(Steinberg::Vst::kParamValuesChanged);
    setDirty(true);
}

SpecResult PolyControllerBase::loadSpec(std::string_view document, const std::string& fileName) {
    SpecResult result;
    followPlaysParameter();
    result.outcome = loadSpecDocument(cachedState_, heldPiece_, specUndo_, document);
    if (!result.outcome.refusals.empty())
        return result;
    result.ok = true;
    if (result.outcome.isPiece) {
        result.isPiece = true;
        specUndoLabel_ = std::exchange(pieceLabel_, specLabel(fileName));
        pieceReplaced();
        return result;
    }
    grooveReplaced(result, specLabel(fileName));
    return result;
}

SpecResult PolyControllerBase::copyPassage(int passage, int scene) {
    SpecResult result;
    followPlaysParameter();
    const SceneSelect selected = cachedState_.select;
    if (!poly::copyPassage(cachedState_, heldPiece_, specUndo_, passage, scene))
        return result;
    result.ok = true;
    result.outcome.laneNames = heldPiece_.laneNames;
    if (cachedState_.select != selected)
        chooseScene(cachedState_.select);
    grooveReplaced(result, cutLabel(pieceLabel_ + ": " + heldPiece_.passageNames[static_cast<std::size_t>(passage)]));
    return result;
}

void PolyControllerBase::grooveReplaced(SpecResult& result, const std::string& label) {
    result.scene = specUndo_.scene;
    specUndoNames_ = laneNames_;
    resetLaneNames();
    const auto lanes = static_cast<std::size_t>(activeScene().activeLaneCount);
    for (std::size_t i = 0; i < lanes; ++i) {
        auto& name = result.outcome.laneNames[i];
        if (name.empty())
            name = "Lane " + std::to_string(i + 1);
        laneNames_[i] = name;
    }
    specNamesShown_ = true;

    specUndoLabel_ = presetLabel();
    setPresetLabel(label);
    if (specUndo_.chosen)
        sendPieceSettings();
    sceneReplaced(result.scene);
}

void PolyControllerBase::chooseScene(SceneSelect scene) {
    const double value = static_cast<double>(static_cast<uint8_t>(scene)) / 2.0;
    cachedState_.select = scene;
    beginEdit(ParamIDs::kSceneSelect);
    setParamNormalized(ParamIDs::kSceneSelect, value);
    performEdit(ParamIDs::kSceneSelect, value);
    endEdit(ParamIDs::kSceneSelect);
}

std::vector<uint8_t> PolyControllerBase::renderExport(int laneFilter) const {
    // The song's tempo and meter are those the plug-in last saw, and only the tempo mark
    // depends on the tempo.
    const auto* song = uiSnapshot_;
    const double tempo = song ? song->tempoBpm.load(std::memory_order_relaxed) : 120.0;
    if (playsPiece())
        return renderPieceToSMF(*heldPiece_.piece, heldPiece_.laneNames, tempo);
    const int bars = song ? song->captureBars.load(std::memory_order_relaxed) : 8;
    const int numerator = song ? song->timeSigNumerator.load(std::memory_order_relaxed) : 4;
    const int denominator = song ? song->timeSigDenominator.load(std::memory_order_relaxed) : 4;
    return renderPatternToSMF(cachedState_, bars, tempo, numerator, denominator, laneFilter);
}

SpecResult PolyControllerBase::undoSpec() {
    SpecResult result;
    const int scene = specUndo_.scene;
    result.isPiece = specUndo_.isPiece;
    if (!undoSpecDocument(cachedState_, heldPiece_, specUndo_))
        return result;
    result.ok = true;
    if (result.isPiece) {
        pieceLabel_ = specUndoLabel_;
        pieceReplaced();
        return result;
    }
    result.scene = scene;
    if (specNamesShown_)
        laneNames_ = specUndoNames_;
    specNamesShown_ = false;
    (scene == 1 ? sceneBLabel_ : sceneALabel_) = specUndoLabel_;
    sendPieceSettings();
    sceneReplaced(scene);
    return result;
}

void PolyControllerBase::followPlaysParameter() {
    cachedState_.piece.chosen = getParamNormalized(ParamIDs::kPlaysPiece) > 0.5;
}

void PolyControllerBase::choosePiece(bool piece) {
    const double value = piece ? 1.0 : 0.0;
    beginEdit(ParamIDs::kPlaysPiece);
    setParamNormalized(ParamIDs::kPlaysPiece, value);
    performEdit(ParamIDs::kPlaysPiece, value);
    endEdit(ParamIDs::kPlaysPiece);
}

void PolyControllerBase::setPieceStart(int bar) {
    followPlaysParameter();
    auto& playback = cachedState_.piece.playback;
    playback.startBar = std::clamp(bar, 1, kMaxPieceStartBar);
    TransportContext song{}; // 4/4 until the processor is there to ask
    if (uiSnapshot_) {
        song.timeSigNumerator = uiSnapshot_->timeSigNumerator.load(std::memory_order_relaxed);
        song.timeSigDenominator = uiSnapshot_->timeSigDenominator.load(std::memory_order_relaxed);
    }
    playback.barPpq = song.ppqPerBar();
    sendPieceSettings();
    setDirty(true);
}

void PolyControllerBase::setPieceRepeat(bool repeat) {
    followPlaysParameter();
    cachedState_.piece.playback.repeat = repeat;
    sendPieceSettings();
    setDirty(true);
}

bool PolyControllerBase::playsPiece() const {
    return heldPiece_.piece && const_cast<PolyControllerBase*>(this)->getParamNormalized(ParamIDs::kPlaysPiece) > 0.5;
}

std::string PolyControllerBase::piecePositionJson() const {
    if (!playsPiece())
        return "";
    const double song = uiSnapshot_ ? uiSnapshot_->songPpq.load(std::memory_order_relaxed) : 0.0;
    return piecePositionToJson(piecePositionAt(*heldPiece_.piece, cachedState_.piece.playback, song));
}

void PolyControllerBase::describePiece() {
    pieceJson_ = pieceToJson(heldPiece_, pieceLabel_);
}

void PolyControllerBase::pieceReplaced() {
    describePiece();
    sendPiece();
    setParamNormalized(ParamIDs::kPlaysPiece, cachedState_.piece.chosen ? 1.0 : 0.0);
    // As in sceneReplaced(): a value that changed, and no edit.
    if (componentHandler)
        componentHandler->restartComponent(Steinberg::Vst::kParamValuesChanged);
    setDirty(true);
}

void PolyControllerBase::sendPiece() {
    if (auto* msg = allocateMessage()) {
        msg->setMessageID("PieceUpdate");
        if (auto* attrs = msg->getAttributes()) {
            if (heldPiece_.piece)
                attrs->setBinary("piece", heldPiece_.piece.get(), static_cast<Steinberg::uint32>(sizeof(Piece)));
            attrs->setBinary("settings", &cachedState_.piece,
                             static_cast<Steinberg::uint32>(sizeof(cachedState_.piece)));
        }
        sendMessage(msg);
        msg->release();
    }
}

void PolyControllerBase::sendPieceSettings() {
    if (auto* msg = allocateMessage()) {
        msg->setMessageID("PieceSettingsUpdate");
        if (auto* attrs = msg->getAttributes())
            attrs->setBinary("settings", &cachedState_.piece,
                             static_cast<Steinberg::uint32>(sizeof(cachedState_.piece)));
        sendMessage(msg);
        msg->release();
    }
}

void PolyControllerBase::sendScene(int scene) {
    if (scene < 0 || scene > 1)
        return;
    if (auto* msg = allocateMessage()) {
        msg->setMessageID("SceneUpdate");
        if (auto* attrs = msg->getAttributes()) {
            const GrooveState& groove = scene == 1 ? cachedState_.sceneB : cachedState_.sceneA;
            attrs->setInt("scene", scene);
            attrs->setBinary("groove", &groove, static_cast<Steinberg::uint32>(sizeof(groove)));
        }
        sendMessage(msg);
        msg->release();
    }
}

} // namespace poly
