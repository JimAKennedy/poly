// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2024-2026 Jim Kennedy
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "poly/piece.h"
#include "poly/scene.h"
#include "poly/types.h"

namespace Steinberg {
namespace Vst {
class AudioEffect;
class EditController;
} // namespace Vst
} // namespace Steinberg

namespace poly {
class PolyControllerBase;
struct SceneState;
struct UISnapshot;
} // namespace poly

namespace poly {
namespace test {

struct MidiEvent {
    enum Type : uint8_t { NoteOn, NoteOff };
    Type type;
    double ppqPosition;
    int16_t pitch;
    float velocity;
    int16_t channel;
    int32_t sampleOffset;
};

class PolyTestHost {
public:
    PolyTestHost();
    ~PolyTestHost();

    PolyTestHost(const PolyTestHost&) = delete;
    PolyTestHost& operator=(const PolyTestHost&) = delete;

    bool setup(double sampleRate = 44100.0, int blockSize = 512);
    void teardown();

    // --- IConnectionPoint lifecycle (M046 S02 P3) ---
    // Wires processor <-> controller via IConnectionPoint::connect on both sides — matches
    // what real DAWs (Cubase, JUCE hosts) do at plugin load. Called automatically by setup()
    // so most tests see the full lifecycle; exposed here for tests that need to reconnect.
    // Returns false if either side lacks IConnectionPoint or the connect calls fail.
    bool connectComponents();
    // Symmetric IConnectionPoint::disconnect on both sides. Called automatically by teardown()
    // before terminate/release. After a clean disconnect, the controller's cached uiSnapshot_
    // pointer MUST be nulled (that's the P3 invariant — see PolyControllerBase::disconnect).
    void disconnectComponents();
    // Returns the controller's cached processor-side UISnapshot pointer.
    // Null before connect() and after disconnect(); non-null while connected once the
    // UISnapshotPtr message has been delivered via notify().
    poly::UISnapshot* controllerUiSnapshot() const;

    void playBars(double bars, double tempo);
    void processBlock(double ppqStart, double tempo, bool playing, bool looping = false, double loopStart = 0.0,
                      double loopEnd = 0.0);
    void stopAndFlush(double ppqPos, double tempo);

    // The real controller, for tests that act as the editor does.
    poly::PolyControllerBase& controller() { return *controller_; }

    // --- M034 S02: host time-signature injection (non-4-4 meter boundary proof) ---
    // Sets a host time signature that every subsequent processBlock() publishes on
    // ProcessContext with the kTimeSigValid flag — modelling a DAW project in a
    // non-4-4 meter (e.g. 3/4, 7/8). This is the ONLY path that reaches the
    // processor's kTimeSigValid branch (processor.cpp:138-147), which populates
    // tc_.timeSigNumerator/Denominator — the same TransportContext handed to
    // chainState_.update() and engine_.renderRange() every block. Until set (or
    // after clearHostTimeSignature()) processBlock() omits kTimeSigValid, so the
    // processor falls back to 4/4 and all existing host tests stay byte-identical.
    void setHostTimeSignature(int numerator, int denominator);
    void clearHostTimeSignature();

    // --- Host-side state IO (real IBStream via Steinberg::MemoryStream) ---
    // saveState() calls processor->getState() end-to-end and returns the serialized bytes.
    // loadState() calls processor->setState(); if a controller is attached, it also invokes
    // controller->setComponentState(bytes) so the controller-side param cache mirrors the
    // restored processor state — matches the host contract pluginval exercises.
    // Returns an empty vector on failure.
    std::vector<uint8_t> saveState();
    bool loadState(const std::vector<uint8_t>& bytes);
    // The bytes a project holding these scenes and no piece would give loadState(), and the
    // scenes the plug-in would save now.
    static std::vector<uint8_t> stateBytes(const poly::SceneState& scenes);
    poly::SceneState savedScenes();

    // --- Full-DAW pluginval-mimic state IO ---
    // saveFullPluginState() serializes BOTH processor and controller state in one blob,
    // the way JUCE-based hosts (including pluginval) do via getStateInformation. Layout:
    //   [uint32 procLen][procBytes][uint32 ctrlLen][ctrlBytes]
    // loadFullPluginState() unpacks the blob and calls, in order:
    //   1. processor->setState(procBytes)
    //   2. controller->setComponentState(procBytes) — DAW sync contract
    //   3. controller->setState(ctrlBytes)          — controller-owned state has the last word
    // This is the loop pluginval exercises when it reports "Param not restored on
    // setStateInformation" — use these helpers (not saveState/loadState) for tests that
    // reproduce controller-side param round-trip.
    std::vector<uint8_t> saveFullPluginState();
    bool loadFullPluginState(const std::vector<uint8_t>& bytes);

    // Dispatches a SceneUpdate message holding any bytes, so tests can send a wrong one.
    void injectScene(int scene, const void* groove, size_t size);

    // Dispatches a PieceUpdate message holding any bytes, or none for no piece, and one that
    // holds the settings alone.
    void injectPiece(const void* piece, size_t size, const poly::PieceSettings& settings);
    void injectPieceSettings(const poly::PieceSettings& settings);

    // Dispatches a NoteMapUpdate message through processor->notify(). The edit is parked in
    // pendingNoteMap_ and drained into sceneState_ on the next process() block. Used to model
    // a controller-driven scene-state edit in save-after-stop regression tests.
    void injectNoteMap(const std::array<int16_t, 128>& map);

    // --- Controller-side parameter access (pluginval-mimic path) ---
    // setParamOnController: pushes a normalized value into the controller's param cache
    // via IEditController::setParamNormalized. Does NOT touch the processor. Mirrors
    // pluginval's setParamNormalized calls between save/restore.
    bool setParamOnController(uint32_t paramId, double normalizedValue);
    // getParamOnController: reads back the controller-cached normalized value. Returns
    // -1.0 if no controller is attached.
    double getParamOnController(uint32_t paramId) const;
    // injectParamChangeThroughProcess: queues a normalized value onto a fresh
    // IParameterChanges/IParamValueQueue that will be handed to the next processBlock()
    // call. Models the standard VST3 automation path — this IS the working path.
    void injectParamChangeThroughProcess(uint32_t paramId, double normalizedValue);

    // --- M046 S03 P4: UI-to-audio handshake burst injectors ---
    // Each helper dispatches ONE notify() call to the processor with a distinct payload.
    // Tests call these back-to-back without processBlock() between to reproduce the P4
    // TOCTOU race: on current HEAD the second call silently overwrites the first, and
    // the drop counter stays at zero (proof of silent loss). After S03 T02's 2-slot
    // exchange, the drop counter increments to 1 on the second call.
    void injectCellSizes(int laneIndex, const std::array<int, poly::kMaxSteps>& sizes);
    void injectTimelinePattern(int laneIndex, const std::array<bool, poly::kMaxSteps>& pattern, int patternLength);
    void injectMicroTiming(int laneIndex, const std::array<float, poly::kMaxSteps>& timingMs);
    void injectEnvelope(int laneIndex, int envelopeIndex, bool active, const poly::Envelope& envelope);
    void injectAccentMask(int laneIndex, const std::array<float, poly::kMaxSteps>& steps);

    // Read-only handshake drop counter snapshot. Reflects the number of writer-side
    // overwrites of unconsumed publishes for each handshake site. Zero on HEAD; expected
    // to increment after S03 T02 lands the 2-slot exchange.
    struct HandshakeDropSnapshot {
        uint64_t state = 0;
        uint64_t noteMap = 0;
        uint64_t cellSizes = 0;
        uint64_t timeline = 0;
        uint64_t microTiming = 0;
        uint64_t envelope = 0;
        uint64_t accentMask = 0;
        uint64_t scene = 0;
        uint64_t piece = 0;
        uint64_t pieceSettings = 0;
    };
    HandshakeDropSnapshot handshakeDrops() const;

    // --- M046 S05 P7: SceneSelect-aware controller state feed ---
    // Serializes a full SceneState (both sceneA and sceneB plus select/morph) via
    // writeSceneState and pushes it through controller->setComponentState. Used to
    // reproduce the P7 controller-only-publishes-Scene-A defect: after
    // setComponentState with select=SceneSelect::B, the controller's setParamNormalized
    // publishes must reflect sceneB values, not sceneA. RED on current HEAD because
    // controller_base.cpp:225 hardcodes `cachedState_.sceneA` instead of activeScene().
    bool feedComponentState(const SceneState& scene);

    // --- M051 S06: preset-label persistence (v3 controller state) ---
    // Sets/reads the controller's cosmetic preset label for the CURRENTLY selected
    // scene so tests can prove it survives the controller getState/setState
    // round-trip (project reload) and that A and B stay independent. Returns
    // false / empty when no controller is attached. setControllerScene switches
    // which scene the label accessors target.
    bool setControllerScene(poly::SceneSelect select);
    bool setControllerPresetLabel(const std::string& label);
    std::string controllerPresetLabel() const;

    // --- M046 S04 P5/P6: note-off integrity injector + counter ---
    // injectPendingNoteOff pokes a synthetic entry straight into the processor's
    // pendingNoteOffs_ buffer. Used to (a) reproduce the P5 "straggler emits below
    // ppqStart" defect by injecting an off with ppqOff < the current block window,
    // and (b) prefill the buffer to kCapacity so a subsequent note-on triggers the
    // P6 overflow-drop path.
    void injectPendingNoteOff(double ppqOff, int16_t pitch, int16_t channel);
    // Read-only note-off drop count. Zero on HEAD (silent overflow); increments after
    // S04 T03 lands the return-value check + drop counter bump.
    uint64_t noteOffDrops() const;

    // --- M046 S06 P9: MIDI capture buffer accessors (loop-wrap defect) ---
    // pushCapturedNote pokes a synthetic entry straight into the processor's
    // captureBuffer_ so tests can seed known state prior to a loop-wrap block
    // and observe whether the buffer survives. capturedNoteCount reads back the
    // buffer size after processBlock. On HEAD, a loop-wrap block trips the
    // transport-jump detector and captureBuffer_ is cleared to zero. After
    // S06 T02, wrap-detection distinguishes wrap from real jump and the seeded
    // notes survive.
    void pushCapturedNote(const NoteEvent& note);
    size_t capturedNoteCount() const;

    // --- M051 S08: arm->capture->complete state machine drivers/observers ---
    // armCapture/resetCapture dispatch the ArmCapture/ResetCapture notify()
    // messages the WebUI bridge will send (T03); the command is applied on the
    // next processBlock(). captureState reads the processor's runtime state
    // (0=idle, 1=armed, 2=capturing, 3=complete). exportReady/frozenEventCount/
    // frozenEvents expose the frozen export window so a test can prove it is
    // populated at `complete` and byte-stable after further play.
    void armCapture();
    void resetCapture();
    int captureState() const;
    bool exportReady() const;
    size_t frozenEventCount() const;
    std::vector<poly::NoteEvent> frozenEvents() const;

    // T03: Read-only handshake applied counter snapshot. Incremented by the RT reader
    // on every successful consume(). Paired with handshakeDrops() to prove the
    // no-silent-loss invariant: issued == applied + drops.
    struct HandshakeAppliedSnapshot {
        uint64_t state = 0;
        uint64_t noteMap = 0;
        uint64_t cellSizes = 0;
        uint64_t timeline = 0;
        uint64_t microTiming = 0;
        uint64_t envelope = 0;
        uint64_t accentMask = 0;
        uint64_t scene = 0;
        uint64_t piece = 0;
        uint64_t pieceSettings = 0;
    };
    HandshakeAppliedSnapshot handshakeApplied() const;

    const std::vector<MidiEvent>& events() const { return events_; }
    void clearEvents() { events_.clear(); }

    std::vector<MidiEvent> noteOnEvents() const;
    std::vector<MidiEvent> noteOffEvents() const;

    // --- M046 S07 P10: outputParameterChanges observer ---
    // Returns the LAST value queued for `paramId` on data.outputParameterChanges
    // during the most recent processBlock() call. Cleared and rebuilt each block.
    // Returns std::nullopt when no point was emitted for that paramId in the last
    // block. Used to prove the P10 fix: after T02, kExportTrigger bounces back to
    // 0.0 in the same block it was consumed, so a dedupe-aware host sees a fresh
    // 0->1 transition on the next click.
    std::optional<double> lastOutputParamValue(uint32_t paramId) const;

    double sampleRate() const { return sampleRate_; }
    int blockSize() const { return blockSize_; }
    double ppqPerBlock(double tempo) const;

private:
    Steinberg::Vst::AudioEffect* processor_ = nullptr;
    poly::PolyControllerBase* controller_ = nullptr;
    double sampleRate_ = 44100.0;
    int blockSize_ = 512;
    bool active_ = false;
    // M034 S02: host time signature injected into every processBlock() when both
    // are > 0. 0/0 (the default) means "host publishes no kTimeSigValid" — the
    // pre-M034 behavior every existing test relies on.
    int hostTimeSigNum_ = 0;
    int hostTimeSigDen_ = 0;
    std::vector<MidiEvent> events_;
    std::vector<float> leftBuf_;
    std::vector<float> rightBuf_;
    // Pending param changes to be flushed on the next processBlock() call via inputParameterChanges.
    std::vector<std::pair<uint32_t, double>> pendingParamChanges_;
    // Last value emitted for each paramId via data.outputParameterChanges during the
    // most recent processBlock(). Cleared each block, then repopulated with the trailing
    // point of every queue. Backs lastOutputParamValue() for P10 regression tests.
    std::unordered_map<uint32_t, double> lastOutputParams_;
};

} // namespace test
} // namespace poly
