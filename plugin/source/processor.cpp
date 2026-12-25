// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2024-2026 Jim Kennedy
#include "processor.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "pluginterfaces/base/ibstream.h"
#include "pluginterfaces/vst/ivstevents.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "pluginterfaces/vst/ivstprocesscontext.h"

#include "plugids.h"
#include "poly/constraint.h"
#include "poly/envelope.h"
#include "poly/euclidean.h"
#include "poly/macro.h"
#include "poly/params_def.h"
#include "poly/scene.h"
#include "poly/smf_writer.h"
#include "poly/state_io.h"

namespace poly {

PolyProcessor::PolyProcessor() {
    setControllerClass(kPolyControllerUID);

    struct LaneDef {
        int16_t note;
        int steps;
        int sub;
        int hits;
        Role role;
    };
    static constexpr LaneDef kDefs[kMaxLanes] = {
        {36, 4, 4, 4, Role::AnchorPulse}, // Kick: 4-on-the-floor
        {38, 4, 4, 2, Role::Backbeat},    // Snare: backbeat
        {42, 8, 8, 8, Role::Shimmer},     // Closed HH: 8ths
        {45, 5, 16, 3, Role::Ghost},      // Low Tom: polymetric 5/16
        {46, 7, 8, 4, Role::Accent},      // Open HH: polymetric 7/8
        {39, 3, 16, 2, Role::Ornament},   // Clap: polymetric 3/16
        {43, 6, 16, 4, Role::Fill},       // Low Tom 2: polymetric 6/16
        {50, 9, 16, 5, Role::Custom},     // High Tom: polymetric 9/16
    };
    for (int i = 0; i < kMaxLanes; ++i) {
        sceneState_.sceneA.lanes[i].id = i;
        sceneState_.sceneA.lanes[i].role = kDefs[i].role;
        sceneState_.sceneA.lanes[i].midiNote = kDefs[i].note;
        sceneState_.sceneA.lanes[i].cycle = {kDefs[i].steps, kDefs[i].sub};
        sceneState_.sceneA.lanes[i].hitCount = kDefs[i].hits;
    }
}

Steinberg::tresult PLUGIN_API PolyProcessor::initialize(Steinberg::FUnknown* context) {
    auto result = AudioEffect::initialize(context);
    if (result != Steinberg::kResultOk)
        return result;

    addAudioOutput(STR16("Stereo Out"), Steinberg::Vst::SpeakerArr::kStereo);
    addEventOutput(STR16("MIDI Out"), 16);

    return Steinberg::kResultOk;
}

Steinberg::tresult PLUGIN_API PolyProcessor::setActive(Steinberg::TBool state) {
    if (state) {
        pendingNoteOffs_.clear();
        noteBuffer_.clear();
        captureBuffer_.clear();
        exportTriggered_ = false;
        // M051 S08: capture state machine is runtime-only — reset to idle on
        // (re)activation so a project reload never restores a stale capture.
        captureState_ = CaptureState::Idle;
        captureStartPpq_ = -1.0;
        captureTempo_ = 0.0;
        captureCommand_.store(0, std::memory_order_release);
        exportEventCount_ = 0;
        exportReady_.store(false, std::memory_order_release);
        expectedNextPpq_ = -1.0;
        macroSmoother_.initialized = false;
        chainState_.reset();
        // P2 fix (M046 S01 T03): publish initial stateSnapshot_ before the audio thread
        // starts running so a cold getState() (host loads preset / queries state before
        // the first processBlock) reads a well-defined snapshot instead of falling back
        // to a live sceneState_ read that could race a concurrent process() publish.
        stateSnapshot_ = sceneState_;
        snapshotReady_.store(true, std::memory_order_release);
    }
    return AudioEffect::setActive(state);
}

Steinberg::tresult PLUGIN_API PolyProcessor::connect(Steinberg::Vst::IConnectionPoint* other) {
    auto result = AudioEffect::connect(other);
    if (result == Steinberg::kResultOk || result == Steinberg::kResultTrue) {
        sendSnapshotPointer();
    }
    return result;
}

void PolyProcessor::sendSnapshotPointer() {
    // No processor-side disconnect override: the pointer we ship (`&uiSnapshot_`)
    // refers to a member of this processor and lives as long as the processor does,
    // so nothing on the sender side can dangle. The controller nulls its cached copy
    // via PolyControllerBase::disconnect() when the DAW tears the connection down.
    if (auto* msg = allocateMessage()) { // RT-SAFE-OK: connect() runs on message thread
        msg->setMessageID("UISnapshotPtr");
        if (auto* attrs = msg->getAttributes()) {
            attrs->setInt("ptr", reinterpret_cast<Steinberg::int64>(&uiSnapshot_));
        }
        sendMessage(msg); // RT-SAFE-OK: connect() runs on message thread
        msg->release();
    }
}

void PolyProcessor::updateTransportContext(const Steinberg::Vst::ProcessData& data) {
    if (!data.processContext)
        return;

    auto& ctx = *data.processContext;
    tc_.tempo = ctx.tempo;
    tc_.sampleRate = ctx.sampleRate;
    tc_.blockSize = data.numSamples;
    tc_.playing = (ctx.state & Steinberg::Vst::ProcessContext::kPlaying) != 0;
    tc_.looping = (ctx.state & Steinberg::Vst::ProcessContext::kCycleActive) != 0;

    if (ctx.state & Steinberg::Vst::ProcessContext::kCycleValid) {
        tc_.loopStartPpq = ctx.cycleStartMusic;
        tc_.loopEndPpq = ctx.cycleEndMusic;
    }

    // M051 S02 E6: read host time signature when the host publishes one.
    // Sanitize to plausible ranges (numerator 1..32, denominator ∈ {1,2,4,8,16,32})
    // so a garbage host reading can't propagate a nonsense ppqPerBar() into the
    // engine. Fall back to 4/4 on missing flag or invalid values.
    tc_.timeSigNumerator = 4;
    tc_.timeSigDenominator = 4;
    if (ctx.state & Steinberg::Vst::ProcessContext::kTimeSigValid) {
        const int32_t num = ctx.timeSigNumerator;
        const int32_t den = ctx.timeSigDenominator;
        const bool numOk = num >= 1 && num <= 32;
        const bool denOk = (den == 1 || den == 2 || den == 4 || den == 8 || den == 16 || den == 32);
        if (numOk && denOk) {
            tc_.timeSigNumerator = static_cast<int16_t>(num);
            tc_.timeSigDenominator = static_cast<int16_t>(den);
        }
    }
    // Publish to UI snapshot for the WebUI header display (relaxed — value
    // is stable per-block, no ordering requirement with other fields).
    uiSnapshot_.timeSigNumerator.store(tc_.timeSigNumerator, std::memory_order_relaxed);
    uiSnapshot_.timeSigDenominator.store(tc_.timeSigDenominator, std::memory_order_relaxed);
    uiSnapshot_.tempoBpm.store(tc_.tempo, std::memory_order_relaxed);

    if (ctx.state & Steinberg::Vst::ProcessContext::kProjectTimeMusicValid) {
        double ppqStart = ctx.projectTimeMusic;
        double beatsPerSample = tc_.tempo > 0.0 ? tc_.tempo / (60.0 * tc_.sampleRate) : 0.0;
        tc_.ppqStart = ppqStart;
        tc_.ppqEnd = ppqStart + data.numSamples * beatsPerSample;

        constexpr double kJumpThreshold = 0.001;
        tc_.jumped = (expectedNextPpq_ >= 0.0 && std::abs(ppqStart - expectedNextPpq_) > kJumpThreshold);

        // M046 S06 P9: distinguish natural loop wraps from real scrubs. When
        // looping is active and the transport jumps back to loopStart, treat
        // it as a wrap regardless of where the previous block ended — DAWs do
        // not guarantee a block boundary lands exactly on loopEnd. Dynamic
        // tolerance keeps detection robust across common block sizes
        // (64…8192 samples). Wrapped blocks preserve capture buffer, chain
        // state, and macro smoother; genuine scrubs (looping=false) still
        // clear them.
        tc_.wrappedLoop = false;
        if (tc_.jumped && tc_.looping && tc_.loopEndPpq > tc_.loopStartPpq) {
            const double wrapTol = std::max(0.01, 2.0 * beatsPerSample * static_cast<double>(data.numSamples));
            const bool startedAtLoopStart = std::abs(ppqStart - tc_.loopStartPpq) <= wrapTol;
            const bool jumpedBackward = ppqStart < expectedNextPpq_;
            tc_.wrappedLoop = startedAtLoopStart && jumpedBackward;
        }

        expectedNextPpq_ = tc_.ppqEnd;
    } else {
        tc_.ppqStart = 0.0;
        tc_.ppqEnd = 0.0;
        tc_.jumped = false;
        tc_.wrappedLoop = false;
        expectedNextPpq_ = -1.0;
    }
    uiSnapshot_.songPpq.store(tc_.ppqStart, std::memory_order_relaxed);
}

void PolyProcessor::handleTransportJump(Steinberg::Vst::IEventList* outputEvents) {
    if (!tc_.jumped)
        return;

    // M051 S08: a transport jump (seek, loop wrap, tempo-driven discontinuity)
    // mid-capture breaks the contiguous N-bar window — cancel back to Armed and
    // clear so the user re-arms for a clean capture. Only fires while Capturing;
    // an Armed or Idle machine is unaffected (it simply re-latches next boundary).
    if (captureState_ == CaptureState::Capturing) {
        captureState_ = CaptureState::Armed;
        captureStartPpq_ = -1.0;
        captureTempo_ = 0.0;
        captureBuffer_.clear();
    }

    // M046 S06 P9: preserve capture across natural loop wraps. Genuine scrubs
    // (jumped=true, wrappedLoop=false) still clear so stragglers don't leak
    // across the discontinuity.
    if (!tc_.wrappedLoop)
        captureBuffer_.clear();
    if (outputEvents) {
        PendingNoteOff allOffs[PendingNoteOffBuffer::kCapacity];
        size_t n = pendingNoteOffs_.flushDue(-1e12, 1e12, allOffs, PendingNoteOffBuffer::kCapacity);
        for (size_t i = 0; i < n; ++i) {
            Steinberg::Vst::Event ev = {};
            ev.busIndex = 0;
            ev.sampleOffset = 0;
            ev.ppqPosition = tc_.ppqStart;
            ev.type = Steinberg::Vst::Event::kNoteOffEvent;
            ev.noteOff.channel = allOffs[i].channel;
            ev.noteOff.pitch = allOffs[i].pitch;
            ev.noteOff.velocity = 0.0f;
            ev.noteOff.noteId = -1;
            outputEvents->addEvent(ev);
        }
    }
    pendingNoteOffs_.clear();
}

void PolyProcessor::emitMidiOutput(Steinberg::Vst::IEventList* outputEvents, Steinberg::int32 numSamples) {
    // M046 S07 P12: stage events into emitScratch_ then sort by sampleOffset
    // before addEvent(). flushDue's swap-remove compaction (bridge.cpp) returns
    // stragglers in arbitrary order; JUCE-based hosts and older Bitwig builds
    // reject non-monotonic event sequences, silently dropping MIDI. Insertion
    // sort is stable (preserves due-offs-before-note-ons when sampleOffset
    // ties — musically correct: earlier-block offs land before this-block ons)
    // and does no heap allocation (RT-safe), and n is small in practice.
    size_t count = 0;

    PendingNoteOff dueOffs[kMaxEventsPerBlock];
    size_t numDue = pendingNoteOffs_.flushDue(tc_.ppqStart, tc_.ppqEnd, dueOffs, kMaxEventsPerBlock);

    for (size_t i = 0; i < numDue; ++i) {
        auto& ev = emitScratch_[count++];
        ev = {};
        ev.busIndex = 0;
        ev.sampleOffset = ppqToSampleOffset(dueOffs[i].ppqOff, tc_.ppqStart, tc_.tempo, tc_.sampleRate, numSamples);
        ev.ppqPosition = dueOffs[i].ppqOff;
        ev.type = Steinberg::Vst::Event::kNoteOffEvent;
        ev.noteOff.channel = dueOffs[i].channel;
        ev.noteOff.pitch = dueOffs[i].pitch;
        ev.noteOff.velocity = 0.0f;
        ev.noteOff.noteId = -1;
    }

    // region:emit-note-on
    for (size_t i = 0; i < noteBuffer_.count; ++i) {
        const auto& note = noteBuffer_.events[i];

        auto& ev = emitScratch_[count++];
        ev = {};
        ev.busIndex = 0;
        ev.sampleOffset = ppqToSampleOffset(note.ppqPosition, tc_.ppqStart, tc_.tempo, tc_.sampleRate, numSamples);
        ev.ppqPosition = note.ppqPosition;
        ev.type = Steinberg::Vst::Event::kNoteOnEvent;
        auto mappedPitch = sceneState_.noteMap.apply(note.pitch);
        ev.noteOn.channel = note.channel;
        ev.noteOn.pitch = mappedPitch;
        ev.noteOn.velocity = note.velocity;
        ev.noteOn.noteId = -1;

        const PendingNoteOff pendingOff = {
            .ppqOff = note.ppqPosition + note.duration,
            .pitch = mappedPitch,
            .channel = note.channel,
        };
        if (!pendingNoteOffs_.push(pendingOff)) {
            // Buffer is full: better a truncated note than a stuck one. Emit
            // an immediate best-effort note-off in this same block and bump
            // the drop counter so the caller (and tests) can observe the
            // pressure.
            noteOffDrops_.fetch_add(1, std::memory_order_relaxed);
            auto& off = emitScratch_[count++];
            off = {};
            off.busIndex = 0;
            off.sampleOffset = ev.sampleOffset;
            off.ppqPosition = pendingOff.ppqOff;
            off.type = Steinberg::Vst::Event::kNoteOffEvent;
            off.noteOff.channel = pendingOff.channel;
            off.noteOff.pitch = pendingOff.pitch;
            off.noteOff.velocity = 0.0f;
            off.noteOff.noteId = -1;
        }
    }
    // endregion:emit-note-on

    // Insertion sort by sampleOffset. Stable, no allocation, O(n^2) but n is
    // typically well under 20 per block, so faster than a std::stable_sort in
    // practice — and std::stable_sort may internally allocate (RT-unsafe).
    for (size_t i = 1; i < count; ++i) {
        Steinberg::Vst::Event key = emitScratch_[i];
        size_t j = i;
        while (j > 0 && emitScratch_[j - 1].sampleOffset > key.sampleOffset) {
            emitScratch_[j] = emitScratch_[j - 1];
            --j;
        }
        emitScratch_[j] = key;
    }

    for (size_t i = 0; i < count; ++i)
        outputEvents->addEvent(emitScratch_[i]);
}

void PolyProcessor::bounceExportTriggerZero(Steinberg::Vst::IParameterChanges* outParams) {
    // M046 S07 P10: kExportTrigger is a momentary edge (0→1 = commit). The
    // consume paths clear exportTriggered_ locally but the host never observes
    // the 1→0 fall — dedupe-aware wrappers (JUCE, Cubase) then treat a second
    // Export click as "value unchanged, skip". Bouncing 0.0 back through
    // outputParameterChanges makes the fall visible so subsequent clicks fire.
    if (!outParams)
        return;
    Steinberg::int32 idx;
    auto* queue = outParams->addParameterData(ParamIDs::kExportTrigger, idx);
    if (queue) {
        Steinberg::int32 ptIdx;
        queue->addPoint(0, 0.0, ptIdx);
    }
}

void PolyProcessor::applyCaptureCommand() {
    // M051 S08: drain the message-thread arm/reset command. exchange() guarantees
    // we act on at most one command per block and never miss the clear. Both arm
    // and reset clear the capture buffer + frozen window so the next capture is
    // clean; arm moves to Armed (waiting for a bar boundary), reset returns to Idle.
    const uint8_t cmd = captureCommand_.exchange(0, std::memory_order_acquire);
    if (cmd == 0)
        return;
    captureBuffer_.clear();
    captureStartPpq_ = -1.0;
    captureTempo_ = 0.0;
    exportEventCount_ = 0;
    exportReady_.store(false, std::memory_order_release);
    captureState_ = (cmd == 1) ? CaptureState::Armed : CaptureState::Idle;
}

void PolyProcessor::updateCaptureMachine() {
    // Runs on the audio thread in the playing path, after this block's notes have
    // been pushed into captureBuffer_. All timing derives from absolute PPQ
    // (projectTimeMusic via tc_), never an accumulated block counter (MEM005), so
    // the latch and the N-bar window are stable across loop/tempo/seek.
    const double ppb = tc_.ppqPerBar();
    if (ppb <= 0.0)
        return;

    if (captureState_ == CaptureState::Armed) {
        // Latch on the next bar boundary that falls within this block. The small
        // epsilon lets a ppqStart sitting a hair above an exact boundary still
        // latch at that boundary rather than skipping a whole bar.
        constexpr double kEps = 1e-9;
        const double boundary = std::ceil(tc_.ppqStart / ppb - kEps) * ppb;
        if (boundary < tc_.ppqEnd) {
            captureStartPpq_ = boundary;
            captureTempo_ = tc_.tempo;
            captureState_ = CaptureState::Capturing;
        }
    }

    if (captureState_ == CaptureState::Capturing) {
        // A tempo change mid-capture corrupts the SMF's beats-to-time math — cancel
        // back to Armed (same policy as a transport jump, handled in
        // handleTransportJump) so the user re-arms for a clean window.
        if (captureTempo_ > 0.0 && std::abs(tc_.tempo - captureTempo_) > 1e-6) {
            captureState_ = CaptureState::Armed;
            captureStartPpq_ = -1.0;
            captureTempo_ = 0.0;
            captureBuffer_.clear();
            return;
        }
        // Freeze once the whole [start, start + N bars) window has elapsed. Using
        // ppqEnd guarantees the block covering the window's end has already pushed
        // its notes. extract() over the absolute window is byte-stable after
        // further push()es beyond it (proven at the engine boundary in T01).
        const double endPpq = captureStartPpq_ + static_cast<double>(captureLengthBars_) * ppb;
        if (tc_.ppqEnd >= endPpq) {
            exportEventCount_ =
                captureBuffer_.extract(captureStartPpq_, endPpq, exportEvents_.data(), exportEvents_.size());
            exportTempo_ = tc_.tempo;
            exportReady_.store(true, std::memory_order_release);
            captureState_ = CaptureState::Complete;
        }
    }
}

void PolyProcessor::publishCaptureSnapshot() {
    // Surface the capture progression to the UISnapshot atomics for the WebUI
    // Cloth timeline. Relaxed stores — single writer, 30fps reader, no ordering
    // requirement with the other transport fields.
    const double ppb = tc_.ppqPerBar();
    double progressBars = 0.0;
    if (captureState_ == CaptureState::Capturing && captureStartPpq_ >= 0.0 && ppb > 0.0) {
        progressBars =
            std::clamp((tc_.ppqStart - captureStartPpq_) / ppb, 0.0, static_cast<double>(captureLengthBars_));
    } else if (captureState_ == CaptureState::Complete) {
        progressBars = static_cast<double>(captureLengthBars_);
    }
    uiSnapshot_.captureState.store(static_cast<int>(captureState_), std::memory_order_relaxed);
    uiSnapshot_.captureBars.store(captureLengthBars_, std::memory_order_relaxed);
    uiSnapshot_.captureProgressBars.store(progressBars, std::memory_order_relaxed);
}

// M073: the WebUI played timeline positions each dot by its AGE behind the
// playhead (ageT8 = frame.t8 − onset·2). The frame's t8 is the NORMALIZED
// transport phase (ppqNorm·256, where ppqNorm = fmod(ppqStart, 128)/128), so
// the emission onsets MUST live on the SAME wrapped 128-beat timeline or the
// subtraction mixes an absolute ppq against a normalized one and every dot ages
// out of the [0, cyc8] window — the DAW column then renders blank even while the
// engine is emitting. Wrapping both onto fmod(ppq, 128) keeps them on one clock;
// hits older than the wrap simply fall outside the rolling window (correct — the
// window is only a few eighths), so the seam is imperceptible and self-heals.
static constexpr double kEmissionPpqWrap = 128.0;
static double normalizeEmissionPpq(double ppq) {
    double n = std::fmod(ppq, kEmissionPpqWrap);
    if (n < 0.0)
        n += kEmissionPpqWrap;
    return n;
}

void PolyProcessor::publishEmissions() {
    // M073: append this block's engine emissions into the per-lane UISnapshot
    // rings for the WebUI desk overlay + played timeline. Runs on the audio
    // thread and is RT-safe: only relaxed atomic POD stores into a preallocated
    // fixed array, with no heap use, no locking, no throwing, and no IO.
    // Emissions carry the drifted cycle step and both the grid ppq and the
    // post-timing-shift onset (shiftedPpqPosition), each normalized onto the same
    // wrapped 128-beat timeline as the frame's t8 so the played-timeline age math
    // lines up (see normalizeEmissionPpq above).
    constexpr int cap = UISnapshot::kEmissionRingCap;
    for (size_t i = 0; i < emissionBuffer_.count; ++i) {
        const auto& ee = emissionBuffer_.events[i];
        const int lane = ee.laneIndex;
        if (lane < 0 || lane >= kMaxLanes)
            continue;
        const uint64_t head = uiSnapshot_.emissionHead[lane].load(std::memory_order_relaxed);
        auto& slot = uiSnapshot_.emissionRing[lane][static_cast<int>(head % cap)];
        // Store the payload BEFORE bumping head (release) so the reader that
        // acquires head sees a fully-written slot for the newest entry.
        slot.ppq.store(normalizeEmissionPpq(ee.ppqPosition), std::memory_order_relaxed);
        slot.shiftedPpq.store(normalizeEmissionPpq(ee.shiftedPpqPosition), std::memory_order_relaxed);
        slot.step.store(ee.cycleStep, std::memory_order_relaxed);
        slot.kind.store(ee.kind, std::memory_order_relaxed);
        uiSnapshot_.emissionHead[lane].store(head + 1, std::memory_order_release);
    }
}

static void outputLaneVisualization(Steinberg::Vst::IParameterChanges* outParams, const LaneConfig& cfg, int lane,
                                    double ppqStart, double ppqPerBar, UISnapshot& snap) {
    auto additive = computeAdditiveCells(cfg);
    double laneTempoScale = (cfg.tempoMultiplier > 0.0f) ? 1.0 / static_cast<double>(cfg.tempoMultiplier) : 1.0;
    double cycleBeats = additive.count > 0 ? additive.totalPpq * laneTempoScale
                                           : cfg.cycle.steps * (4.0 / cfg.cycle.subdivision) * laneTempoScale;
    if (cycleBeats <= 0.0)
        return;
    double lanePhase = std::fmod(ppqStart / cycleBeats, 1.0);
    if (lanePhase < 0.0)
        lanePhase += 1.0;

    if (cfg.driftRate != 0.0f) {
        double barPos = ppqStart / 4.0;
        int stepsInCycle = additive.count > 0 ? additive.count : cfg.cycle.steps;
        auto driftSteps = static_cast<int64_t>(std::floor(barPos * static_cast<double>(cfg.driftRate)));
        double driftFrac =
            static_cast<double>(((driftSteps % stepsInCycle) + stepsInCycle) % stepsInCycle) / stepsInCycle;
        lanePhase = std::fmod(lanePhase + driftFrac + 1.0, 1.0);
    }

    Steinberg::int32 idx;
    auto* phaseQueue = outParams->addParameterData(ParamIDs::lanePhaseOutput(lane), idx);
    if (phaseQueue) {
        Steinberg::int32 ptIdx;
        phaseQueue->addPoint(0, lanePhase, ptIdx);
    }
    snap.lanePhases[lane].store(lanePhase, std::memory_order_relaxed);

    double envValue = 0.5;
    if (cfg.envelopeCount > 0) {
        const auto& env = cfg.envelopes[0].envelope;
        double envPhase = computeEnvelopePhase(ppqStart, env.periodBars, env.phaseOffset, ppqPerBar);
        envValue = static_cast<double>(evaluateShapeFull(env, static_cast<float>(envPhase)));
    }

    auto* envQueue = outParams->addParameterData(ParamIDs::envelopeValueOutput(lane), idx);
    if (envQueue) {
        Steinberg::int32 ptIdx;
        envQueue->addPoint(0, envValue, ptIdx);
    }

    double phrasePhase = 0.0;
    if (cfg.phraseLength > 0.0f) {
        double phraseLenPpq = static_cast<double>(cfg.phraseLength);
        double phraseGapPpq = static_cast<double>(cfg.phraseGap);
        double phraseCyclePpq = phraseLenPpq + phraseGapPpq;
        if (phraseCyclePpq > 0.0) {
            double offPpq = static_cast<double>(cfg.phraseOffset);
            double pos = std::fmod(ppqStart - offPpq, phraseCyclePpq);
            if (pos < 0.0)
                pos += phraseCyclePpq;
            phrasePhase = pos / phraseCyclePpq;
        }
    }

    auto* phraseQueue = outParams->addParameterData(ParamIDs::phrasePhaseOutput(lane), idx);
    if (phraseQueue) {
        Steinberg::int32 ptIdx;
        phraseQueue->addPoint(0, phrasePhase, ptIdx);
    }
}

void PolyProcessor::outputParameterFeedback(Steinberg::Vst::ProcessData& data, const GrooveState* resolved) {
    auto* outParams = data.outputParameterChanges;
    if (!outParams)
        return;

    {
        Steinberg::int32 idx;
        auto* ppqQueue = outParams->addParameterData(ParamIDs::kTransportPpqOutput, idx);
        double ppqNorm = std::fmod(tc_.ppqStart, 128.0) / 128.0;
        if (ppqNorm < 0.0)
            ppqNorm += 1.0;
        if (ppqQueue) {
            Steinberg::int32 ptIdx;
            ppqQueue->addPoint(0, ppqNorm, ptIdx);
        }
        uiSnapshot_.ppqNorm.store(ppqNorm, std::memory_order_relaxed);
        uiSnapshot_.playing.store(true, std::memory_order_release);
    }

    if (noteBuffer_.count > 0) {
        for (int lane = 0; lane < kMaxLanes; ++lane) {
            float vel = 0.0f;
            for (size_t i = 0; i < noteBuffer_.count; ++i) {
                if (noteBuffer_.events[i].laneIndex == lane)
                    vel = noteBuffer_.events[i].velocity;
            }
            if (vel > 0.0f) {
                Steinberg::int32 idx;
                auto* queue = outParams->addParameterData(ParamIDs::velocityOutput(lane), idx);
                if (queue) {
                    Steinberg::int32 ptIdx;
                    queue->addPoint(0, vel, ptIdx);
                }
            }
        }
    }

    for (int lane = 0; resolved && lane < kMaxLanes; ++lane) {
        if (resolved->lanes[lane].active)
            outputLaneVisualization(outParams, resolved->lanes[lane], lane, tc_.ppqStart, tc_.ppqPerBar(), uiSnapshot_);
    }

    {
        Steinberg::int32 idx;
        auto* readyQueue = outParams->addParameterData(ParamIDs::kCaptureReady, idx);
        if (readyQueue) {
            Steinberg::int32 ptIdx;
            readyQueue->addPoint(0, captureBuffer_.empty() ? 0.0 : 1.0, ptIdx);
        }
    }

    {
        Steinberg::int32 idx;
        auto* countQueue = outParams->addParameterData(ParamIDs::kCaptureEventCount, idx);
        if (countQueue) {
            Steinberg::int32 ptIdx;
            double norm = static_cast<double>(captureBuffer_.count()) / MidiCaptureBuffer::kCapacity;
            countQueue->addPoint(0, norm, ptIdx);
        }
    }
}

void PolyProcessor::takeState() {
    if (stateSlot_.consume([this](const PendingState& p) {
            sceneState_ = p.scenes;
            sceneNumbers_.fill(p.number);
            settingsNumber_ = p.number;
        }))
        handshakeApplied_.state.fetch_add(1, std::memory_order_relaxed);
}

void PolyProcessor::takeScenes() {
    takeState();
    for (std::size_t i = 0; i < sceneSlots_.size(); ++i) {
        if (!sceneSlots_[i].consume([this, i](const PendingScene& p) {
                // A project can have arrived since the line above. If it was sent before this
                // scene, it can be seen by now, and belongs underneath.
                takeState();
                if (p.number <= sceneNumbers_[i])
                    return;
                (i == 1 ? sceneState_.sceneB : sceneState_.sceneA) = p.groove;
                sceneNumbers_[i] = p.number;
                // The macros of the groove that has gone must not glide into this one.
                if ((sceneState_.select == SceneSelect::B) == (i == 1))
                    macroSmoother_.initialized = false;
            }))
            continue;
        handshakeApplied_.scene.fetch_add(1, std::memory_order_relaxed);
    }
}

void PolyProcessor::takePiece() {
    takeState();
    if (pieceSlot_.consume([this](const PendingPiece& p) {
            takeState(); // as in takeScenes(): a project sent before this goes underneath it
            livePiece_ = p.piece.entryCount > 0 ? &p.piece : nullptr;
            if (p.hasSettings && p.number > settingsNumber_) {
                sceneState_.piece = p.settings;
                settingsNumber_ = p.number;
            }
        }))
        handshakeApplied_.piece.fetch_add(1, std::memory_order_relaxed);
}

void PolyProcessor::takePieceSettings() {
    if (pieceSettingsSlot_.consume([this](const PendingPieceSettings& p) {
            takePiece(); // whatever was sent before the settings goes underneath them
            if (p.after >= settingsNumber_)
                sceneState_.piece = p.settings;
        }))
        handshakeApplied_.pieceSettings.fetch_add(1, std::memory_order_relaxed);
}

GrooveState* PolyProcessor::sceneForEdit(uint32_t number) {
    takeScenes(); // whatever was sent before the edit goes underneath it
    const bool isB = sceneState_.select == SceneSelect::B;
    if (number < sceneNumbers_[isB ? 1 : 0])
        return nullptr;
    return isB ? &sceneState_.sceneB : &sceneState_.sceneA;
}

void PolyProcessor::renderScenes(GrooveState& resolved) {
    if (sceneState_.chain.enabled && sceneState_.chain.entryCount > 0) {
        // M046 S06 P9: don't reset chain progression on a loop wrap — the pattern
        // is designed to keep flowing across the repeat. Real jumps still reset.
        if (tc_.jumped && !tc_.wrappedLoop)
            chainState_.reset();
        sceneState_.select = chainState_.update(sceneState_.chain, tc_.ppqStart, tc_.ppqPerBar());
    }

    // region:process-render
    GrooveState base;
    if (sceneState_.select == SceneSelect::Morph) {
        base = interpolateGrooveState(sceneState_.sceneA, sceneState_.sceneB, sceneState_.morphAmount);
    } else if (sceneState_.select == SceneSelect::B) {
        base = sceneState_.sceneB;
    } else {
        base = sceneState_.sceneA;
    }

    macroSmoother_.setTarget(base.macros);
    // M046 S06 P9: keep the macro smoother continuous across a loop wrap.
    // Snapping mid-groove would defeat the smoother; real scrubs still snap.
    if (tc_.jumped && !tc_.wrappedLoop)
        macroSmoother_.snapToTarget();
    macroSmoother_.advance(tc_.sampleRate, tc_.blockSize);
    base.macros = macroSmoother_.current;

    resolved = resolveConstraints(base, resolveMacros(base));
    // M073: pass the emission buffer so the engine classifies each step
    // (Base/Ghost/Add/Drop) with grid + post-timing-shift onset; drained into
    // the UISnapshot rings below for the WebUI desk overlay + played timeline.
    // Byte-identical NoteEvent output — the emission stream is a display-only
    // side channel (the null-buffer contract proves the notes are unchanged).
    emissionBuffer_.clear();
    // M034 S01: consume the manual-fill latch for exactly one render pass. The
    // transient GrooveState field is never serialized; resolved is a fresh copy
    // each block so it defaults false unless we pulse it here.
    resolved.fillManualTrigger = fillManualTriggered_;
    fillManualTriggered_ = false;
    engine_.renderRange(tc_, resolved, noteBuffer_, &emissionBuffer_);
    publishEmissions();
    // endregion:process-render
}

Steinberg::tresult PLUGIN_API PolyProcessor::process(Steinberg::Vst::ProcessData& data) {
    if (data.numOutputs > 0) {
        for (Steinberg::int32 ch = 0; ch < data.outputs[0].numChannels; ++ch) {
            if (data.outputs[0].channelBuffers32[ch]) {
                std::memset(data.outputs[0].channelBuffers32[ch], 0,
                            static_cast<size_t>(data.numSamples) * sizeof(float));
            }
        }
        data.outputs[0].silenceFlags = 0x3;
    }

    if (auto* paramChanges = data.inputParameterChanges) {
        Steinberg::int32 numParams = paramChanges->getParameterCount();
        for (Steinberg::int32 i = 0; i < numParams; ++i) {
            auto* queue = paramChanges->getParameterData(i);
            if (!queue)
                continue;
            Steinberg::Vst::ParamValue value;
            Steinberg::int32 sampleOffset;
            Steinberg::int32 pointCount = queue->getPointCount();
            if (pointCount > 0 && queue->getPoint(pointCount - 1, sampleOffset, value) == Steinberg::kResultOk) {
                applyParameter(queue->getParameterId(), value);
            }
        }
    }

    // M046 S03 P4 / M031 S01: drain the host→RT handshake slots. `consume()`
    // swaps the reader's private buffer into the triple-buffer mailbox and applies
    // the freshly-taken slot in place; the permutation invariant guarantees the
    // writer never targets that slot, so the reader either applies one publish or
    // none — never a torn read of an in-flight publish, and never a race with the
    // writer's next commit. Drops are surfaced via handshakeDrops_ on the writer
    // side; applied counters (T03) bump here on every successful consume so the
    // "no silent loss" invariant `issued == applied + drops` is directly testable.
    takeScenes();
    takePiece();
    takePieceSettings();
    if (noteMapSlot_.consume([this](const NoteMap& nm) { sceneState_.noteMap = nm; }))
        handshakeApplied_.noteMap.fetch_add(1, std::memory_order_relaxed);
    if (cellSizesSlot_.consume([this](const PendingCellSizes& p) {
            if (auto* scene = sceneForEdit(p.after))
                scene->lanes[p.laneIndex].cellSizes = p.sizes;
        }))
        handshakeApplied_.cellSizes.fetch_add(1, std::memory_order_relaxed);
    if (timelineSlot_.consume([this](const PendingTimelinePattern& p) {
            if (auto* scene = sceneForEdit(p.after)) {
                scene->lanes[p.laneIndex].fixedPattern = p.pattern;
                scene->lanes[p.laneIndex].fixedPatternLength = p.patternLength;
            }
        }))
        handshakeApplied_.timeline.fetch_add(1, std::memory_order_relaxed);
    if (microTimingSlot_.consume([this](const PendingMicroTiming& p) {
            if (auto* scene = sceneForEdit(p.after))
                scene->lanes[p.laneIndex].microTimingMs = p.timingMs;
        }))
        handshakeApplied_.microTiming.fetch_add(1, std::memory_order_relaxed);
    if (envelopeSlot_.consume([this](const PendingEnvelope& p) {
            auto* scene = sceneForEdit(p.after);
            if (!scene)
                return;
            auto& lane = scene->lanes[p.laneIndex];
            // E1 parity (M049 S01, wasm_api.cpp poly_action_set_envelope): clear any
            // gap slots [envelopeCount, envelopeIndex) inactive before growing the
            // count. EnvelopeAssign{} defaults to active=true, so skipping this would
            // resurrect phantom full-depth Velocity envelopes on the audio thread.
            // Plain field assignments into pre-sized arrays only; RT-safe.
            for (int i = lane.envelopeCount; i < p.envelopeIndex; ++i) {
                lane.envelopes[i].envelope = Envelope{};
                lane.envelopes[i].active = false;
            }
            lane.envelopes[p.envelopeIndex].envelope = p.envelope;
            lane.envelopes[p.envelopeIndex].active = p.active;
            if (p.envelopeIndex >= lane.envelopeCount)
                lane.envelopeCount = p.envelopeIndex + 1;
        }))
        handshakeApplied_.envelope.fetch_add(1, std::memory_order_relaxed);
    if (accentMaskSlot_.consume([this](const PendingAccentMask& p) {
            if (auto* scene = sceneForEdit(p.after))
                scene->lanes[p.laneIndex].accents.steps = p.steps;
        }))
        handshakeApplied_.accentMask.fetch_add(1, std::memory_order_relaxed);

    updateTransportContext(data);

    // M051 S08: apply any pending arm/reset command before branching on transport
    // so the WebUI can arm/reset while stopped (state latches on the next play).
    applyCaptureCommand();

    if (!tc_.playing) {
        uiSnapshot_.playing.store(false, std::memory_order_relaxed);
        publishCaptureSnapshot();
        if (!uiSnapshot_.stateReady.load(std::memory_order_acquire)) {
            uiSnapshot_.state = sceneState_;
            uiSnapshot_.stateReady.store(true, std::memory_order_release);
        }
        // P1 fix: republish stateSnapshot_ unconditionally so host-thread getState()
        // sees post-stop edits. Pending notify payloads already drained into sceneState_
        // above (see stateSlot_/noteMapSlot_/envelopeSlot_/etc consume() calls).
        // Unconditional (unlike the playing-path guard below): transport is idle so we
        // are not racing another publish. A stale ready-but-unconsumed snapshot is
        // exactly the P1 hazard — overwriting it with fresher data is the fix.
        // A concurrent getState() read is the P2 torn-read hazard, addressed in T03 by
        // removing the racy fallback and publishing an initial snapshot from setActive.
        stateSnapshot_ = sceneState_;
        snapshotReady_.store(true, std::memory_order_release);
        if (wasPlaying_ && pendingNoteOffs_.count() > 0 && data.outputEvents) {
            PendingNoteOff allOffs[PendingNoteOffBuffer::kCapacity];
            size_t n = pendingNoteOffs_.flushDue(-1e12, 1e12, allOffs, PendingNoteOffBuffer::kCapacity);
            for (size_t i = 0; i < n; ++i) {
                Steinberg::Vst::Event ev = {};
                ev.busIndex = 0;
                ev.sampleOffset = 0;
                ev.ppqPosition = tc_.ppqStart;
                ev.type = Steinberg::Vst::Event::kNoteOffEvent;
                ev.noteOff.channel = allOffs[i].channel;
                ev.noteOff.pitch = allOffs[i].pitch;
                ev.noteOff.velocity = 0.0f;
                ev.noteOff.noteId = -1;
                data.outputEvents->addEvent(ev);
            }
            pendingNoteOffs_.clear();
        }
        if (exportTriggered_ && !exportReady_.load(std::memory_order_acquire)) {
            exportTriggered_ = false;
            exportEventCount_ = captureBuffer_.extractLastBars(captureLengthBars_, exportEvents_.data(),
                                                               exportEvents_.size(), tc_.ppqPerBar());
            exportTempo_ = tc_.tempo;
            exportReady_.store(true, std::memory_order_release);
            bounceExportTriggerZero(data.outputParameterChanges);
        }
        // M073: transport idle — clear the emission rings so the desk overlay +
        // played timeline don't linger on stale marks (mirrors the WASM host's
        // resetLaneEmissions on Stop). Reset head to 0; the reader then reports
        // an empty stream and degrades to positional-pattern-only.
        if (wasPlaying_) {
            for (int lane = 0; lane < kMaxLanes; ++lane)
                uiSnapshot_.emissionHead[lane].store(0, std::memory_order_release);
        }
        wasPlaying_ = false;
        return Steinberg::kResultOk;
    }
    wasPlaying_ = true;

    handleTransportJump(data.outputEvents);

    GrooveState resolved;
    const bool playsPiece = sceneState_.piece.chosen && livePiece_;
    if (playsPiece) {
        // Exact as written: no chain, macro or fill. Going back to the scenes starts from
        // their macros, and does not glide from the ones heard before the piece.
        macroSmoother_.initialized = false;
        fillManualTriggered_ = false;
        renderPiece(tc_, *livePiece_, sceneState_.piece.playback, noteBuffer_);
    } else {
        renderScenes(resolved);
    }

    if (!data.outputEvents)
        return Steinberg::kResultOk;

    emitMidiOutput(data.outputEvents, data.numSamples);

    for (size_t i = 0; i < noteBuffer_.count; ++i) {
        auto mapped = noteBuffer_.events[i];
        mapped.pitch = sceneState_.noteMap.apply(mapped.pitch);
        captureBuffer_.push(mapped);
    }

    // M051 S08: advance the WebUI capture state machine now that this block's
    // notes are in captureBuffer_, then surface the progression to the UISnapshot.
    updateCaptureMachine();
    publishCaptureSnapshot();

    if (exportTriggered_ && !exportReady_.load(std::memory_order_acquire)) {
        exportTriggered_ = false;
        exportEventCount_ = captureBuffer_.extractLastBars(captureLengthBars_, exportEvents_.data(),
                                                           exportEvents_.size(), tc_.ppqPerBar());
        exportTempo_ = tc_.tempo;
        exportReady_.store(true, std::memory_order_release);
        bounceExportTriggerZero(data.outputParameterChanges);
    }

    outputParameterFeedback(data, playsPiece ? nullptr : &resolved);

    // State-snapshot publish: unconditionally republish the latest sceneState_ each
    // playing block. Matches T02's stopped-path semantics — state serialization needs
    // the LATEST scene, not the last-unconsumed one. The T03 setActive(true) initial
    // publish left snapshotReady_ = true, so guarding this on !snapshotReady_ meant
    // scene edits during playback never reached stateSnapshot_ (M046 S01 T05 fix;
    // pluginval regression on PR #80 caught this). The theoretical torn-read window
    // on stateSnapshot_ (writer struct-copy racing reader struct-copy) is the same
    // P2 hazard the pre-T03 fallback carried on sceneState_ — M046 S03 T02 (P4) will
    // replace this with a 2-slot exchange as the durable fix.
    stateSnapshot_ = sceneState_;
    snapshotReady_.store(true, std::memory_order_release);

    if (!uiSnapshot_.stateReady.load(std::memory_order_acquire)) {
        uiSnapshot_.state = sceneState_;
        uiSnapshot_.stateReady.store(true, std::memory_order_release);
    }

    return Steinberg::kResultOk;
}

bool PolyProcessor::applySceneParameter(Steinberg::Vst::ParamID id, double normalized) {
    using namespace ParamIDs;

    if (id == kSceneSelect) {
        int sel = static_cast<int>(std::round(normalized * 2.0));
        sceneState_.select = static_cast<SceneSelect>(std::clamp(sel, 0, 2));
        return true;
    }
    if (id == kSceneMorph) {
        sceneState_.morphAmount = static_cast<float>(normalized);
        return true;
    }
    if (id == kPlaysPiece) {
        sceneState_.piece.chosen = normalized > 0.5;
        return true;
    }
    if (id == kChainEnabled) {
        bool wasEnabled = sceneState_.chain.enabled;
        sceneState_.chain.enabled = (normalized > 0.5);
        if (sceneState_.chain.enabled && !wasEnabled)
            chainState_.reset();
        return true;
    }
    if (id == kChainMode) {
        int m = static_cast<int>(std::round(normalized * 2.0));
        sceneState_.chain.mode = static_cast<ChainMode>(std::clamp(m, 0, 2));
        return true;
    }
    if (id == kChainEntryCount) {
        sceneState_.chain.entryCount = static_cast<int>(std::round(normalized * static_cast<double>(kMaxChainEntries)));
        return true;
    }
    if (id >= kChainEntryBase &&
        id < kChainEntryBase + static_cast<Steinberg::Vst::ParamID>(kMaxChainEntries * kChainParamsPerEntry)) {
        auto rel = static_cast<int>(id - kChainEntryBase);
        int entry = rel / kChainParamsPerEntry;
        int offset = rel % kChainParamsPerEntry;
        if (entry < kMaxChainEntries) {
            auto& e = sceneState_.chain.entries[static_cast<size_t>(entry)];
            if (offset == kChainEntryScene) {
                int sel = static_cast<int>(std::round(normalized * 2.0));
                e.scene = static_cast<SceneSelect>(std::clamp(sel, 0, 2));
            } else if (offset == kChainEntryBars) {
                e.bars = 1 + static_cast<int>(std::round(normalized * 31.0));
            }
        }
        return true;
    }
    return false;
}

static bool applyCoreParam(Steinberg::Vst::ParamID id, double normalized, GrooveState& gs) {
    using namespace ParamIDs;
    if (id < kLaneCoreBase ||
        id >= kLaneCoreBase + static_cast<Steinberg::Vst::ParamID>(kMaxLanes * kCoreParamsPerLane))
        return false;

    auto rel = static_cast<int>(id - kLaneCoreBase);
    int lane = rel / kCoreParamsPerLane;
    int offset = rel % kCoreParamsPerLane;
    auto& cfg = gs.lanes[lane];
    // Scaling lives in poly::params::normToEngineCore (engine/include/poly/params_def.h).
    // This switch only maps offset -> which GrooveState field receives the scaled value.
    const double eng = params::normToEngineCore(static_cast<uint32_t>(offset), normalized);
    switch (offset) {
    case kCoreSteps:
        cfg.cycle.steps = static_cast<int>(eng);
        break;
    case kCoreSubdivision:
        cfg.cycle.subdivision = static_cast<int>(eng);
        break;
    case kCoreHits:
        cfg.hitCount = static_cast<int>(eng);
        break;
    case kCoreRotation:
        cfg.rotation = static_cast<int>(eng);
        break;
    case kCoreMidiNote:
        cfg.midiNote = static_cast<int16_t>(eng);
        break;
    case kCoreCellCount:
        cfg.cellCount = static_cast<int>(eng);
        break;
    case kCoreTimeline: {
        const bool next = (eng > 0.5);
        // M053 S08 T01: seed fixedPattern[] directly in the audio-thread processor
        // on the false→true edge, mirroring web_ui_view.cpp's controller-cache seeding.
        // Without this the processor plays from a stale/empty fixedPattern until the
        // async sendTimelinePattern→timelineSlot_ handshake lands — an audible ~1s
        // self-blank. Seeding here makes the async pattern non-load-bearing for the
        // initial frame. On true→false edge fixedPattern is left intact so re-enabling
        // timeline mode restores manual edits.
        // RT-safe: poly::euclidean fills a pre-allocated std::array (no heap, locks, exceptions, or I/O).
        if (next && !cfg.timeline) {
            poly::euclidean(cfg.hitCount, cfg.cycle.steps, cfg.rotation, cfg.fixedPattern);
            if (cfg.fixedPatternLength == 0) {
                cfg.fixedPatternLength = cfg.cycle.steps;
            }
        }
        cfg.timeline = next;
        break;
    }
    case kCoreFixedPatternLen:
        cfg.fixedPatternLength = static_cast<int>(eng);
        break;
    case kCoreTempoMult:
        cfg.tempoMultiplier = static_cast<float>(eng);
        break;
    case kCoreMidiChannel:
        cfg.midiChannel = static_cast<int16_t>(eng);
        break;
    case kCoreFillEveryN:
        cfg.fillEveryNBars = static_cast<int>(eng);
        break;
    // M002 S01: interlock style and structural overlap. The engine value is
    // already 0..2 for the mode (Kind::KotekanMd) and a step count for the
    // overlap; sanitizeGrooveState clamps both, so a host sending a wild value
    // cannot put the lane outside the enum or past its cycle.
    case kCoreKotekanMode:
        cfg.kotekanMode = static_cast<poly::KotekanMode>(static_cast<uint8_t>(eng));
        break;
    case kCoreKotekanOverlap:
        cfg.kotekanOverlap = static_cast<int>(eng);
        break;
    case kCoreSeedLock: {
        // M034 S03: on the false->true edge, capture the current global seed so
        // this lane keeps deriving every deterministicRand roll from it — a
        // subsequent global reroll (GrooveState::seed change) then leaves the
        // lane byte-identical (poly::laneEffectiveSeed). Unlock leaves laneSeed
        // intact; it only takes effect while seedLocked is true.
        const bool next = (eng > 0.5);
        if (next && !cfg.seedLocked)
            cfg.laneSeed = gs.seed;
        cfg.seedLocked = next;
        break;
    }
    default:
        break;
    }
    return true;
}

static bool applyExpressionParam(Steinberg::Vst::ParamID id, double normalized, GrooveState& gs) {
    using namespace ParamIDs;
    if (id >= static_cast<Steinberg::Vst::ParamID>(kMaxLanes * kParamsPerLane))
        return false;

    int lane = static_cast<int>(id) / kParamsPerLane;
    int offset = static_cast<int>(id) % kParamsPerLane;
    auto& cfg = gs.lanes[lane];
    // Scaling lives in poly::params::normToEngineExpr (engine/include/poly/params_def.h).
    // This switch only maps offset -> which GrooveState field receives the scaled value.
    const double eng = params::normToEngineExpr(static_cast<uint32_t>(offset), normalized);
    switch (offset) {
    case kProbability:
        cfg.probability = static_cast<float>(eng);
        break;
    case kBaseVelocity:
        cfg.baseVelocity = static_cast<uint8_t>(eng);
        break;
    case kEmphasisProb:
        cfg.emphasisProb = static_cast<float>(eng);
        break;
    case kGhostFloor:
        cfg.ghostFloor = static_cast<uint8_t>(eng);
        break;
    case kVelocitySpread:
        cfg.velocitySpread = static_cast<float>(eng);
        break;
    case kSwingAmount:
        cfg.swingAmount = static_cast<float>(eng);
        break;
    case kHumanizeMs:
        cfg.humanizeMs = static_cast<float>(eng);
        break;
    case kNoteDuration:
        cfg.noteDuration = static_cast<float>(eng);
        break;
    case kActive:
        cfg.active = (eng > 0.5);
        break;
    case kPhraseLength:
        cfg.phraseLength = static_cast<float>(eng);
        break;
    case kPhraseGap:
        cfg.phraseGap = static_cast<float>(eng);
        break;
    case kPhraseOffset:
        cfg.phraseOffset = static_cast<float>(eng);
        break;
    case kMutationRate:
        cfg.mutationRate = static_cast<float>(eng);
        break;
    case kDriftRate:
        cfg.driftRate = static_cast<float>(eng);
        break;
    case kTimingOffset:
        cfg.timingOffsetMs = static_cast<float>(eng);
        break;
    case kKotekanSource:
        cfg.kotekanSourceLane = static_cast<int>(eng);
        break;
    default:
        break;
    }
    return true;
}

bool PolyProcessor::applyLaneParameter(Steinberg::Vst::ParamID id, double normalized, GrooveState& gs) {
    return applyCoreParam(id, normalized, gs) || applyExpressionParam(id, normalized, gs);
}

void PolyProcessor::applyParameter(Steinberg::Vst::ParamID id, double normalized) {
    using namespace ParamIDs;

    if (applySceneParameter(id, normalized))
        return;

    auto& gs = (sceneState_.select == SceneSelect::B) ? sceneState_.sceneB : sceneState_.sceneA;

    if (applyLaneParameter(id, normalized, gs))
        return;

    switch (id) {
    case kMacroComplexity:
        gs.macros.complexity = static_cast<float>(normalized);
        break;
    case kMacroDensity:
        gs.macros.density = static_cast<float>(normalized);
        break;
    case kMacroSyncopation:
        gs.macros.syncopation = static_cast<float>(normalized);
        break;
    case kMacroSwing:
        gs.macros.swing = static_cast<float>(normalized);
        break;
    case kMacroTension:
        gs.macros.tension = static_cast<float>(normalized);
        break;
    case kMacroHumanize:
        gs.macros.humanize = static_cast<float>(normalized);
        break;
    case kActiveLaneCount:
        gs.activeLaneCount = 1 + static_cast<int>(std::round(normalized * 7.0));
        break;
    case kSeed:
        gs.seed = static_cast<uint64_t>(std::round(normalized * 999999.0));
        break;
    case kExportTrigger:
        if (normalized > 0.5)
            exportTriggered_ = true;
        break;
    case kFillManualTrigger:
        // M034 S01: momentary edge. Latch on 0->1; the render path consumes it
        // for exactly one pass (forcing the current bar to render as a fill bar)
        // and clears the latch.
        if (normalized > 0.5)
            fillManualTriggered_ = true;
        break;
    case kCaptureLength:
        captureLengthBars_ = 1 + static_cast<int>(std::round(normalized * 31.0));
        break;
    default:
        break;
    }
}

Steinberg::tresult PLUGIN_API PolyProcessor::notify(Steinberg::Vst::IMessage* message) {
    if (!message)
        return Steinberg::kInvalidArgument;

    // M046 S03 P4: each notify handler now writes into the "safe" slot (the one not
    // currently published) and commits via atomic exchange. If commit() reports it
    // displaced a previous unconsumed publish, the drop counter is bumped so the
    // loss is accounted (never silent).
    if (Steinberg::FIDStringsEqual(message->getMessageID(), "NoteMapUpdate")) {
        if (auto* attrs = message->getAttributes()) {
            const void* data = nullptr;
            Steinberg::uint32 size = 0;
            if (attrs->getBinary("map", data, size) == Steinberg::kResultOk && size == sizeof(NoteMap::map)) {
                const int32_t idx = noteMapSlot_.writeSlot();
                std::memcpy(noteMapSlot_.slots[idx].map.data(), data, size);
                if (noteMapSlot_.commit(idx))
                    handshakeDrops_.noteMap.fetch_add(1, std::memory_order_relaxed);
            }
        }
        return Steinberg::kResultOk;
    }

    if (Steinberg::FIDStringsEqual(message->getMessageID(), "SceneUpdate")) {
        if (auto* attrs = message->getAttributes()) {
            Steinberg::int64 scene = -1;
            const void* data = nullptr;
            Steinberg::uint32 size = 0;
            if (attrs->getInt("scene", scene) == Steinberg::kResultOk && (scene == 0 || scene == 1) &&
                attrs->getBinary("groove", data, size) == Steinberg::kResultOk && size == sizeof(GrooveState)) {
                auto& slot = sceneSlots_[static_cast<std::size_t>(scene)];
                const int32_t idx = slot.writeSlot();
                std::memcpy(&slot.slots[idx].groove, data, size);
                slot.slots[idx].number = ++wholesSent_;
                if (slot.commit(idx))
                    handshakeDrops_.scene.fetch_add(1, std::memory_order_relaxed);
            }
        }
        return Steinberg::kResultOk;
    }

    // groove-spec-v2 M003/S01: a whole piece with its settings, or, without bytes, no piece.
    if (Steinberg::FIDStringsEqual(message->getMessageID(), "PieceUpdate")) {
        if (auto* attrs = message->getAttributes()) {
            const void* settings = nullptr;
            const void* data = nullptr;
            Steinberg::uint32 settingsSize = 0;
            Steinberg::uint32 size = 0;
            const bool hasPiece = attrs->getBinary("piece", data, size) == Steinberg::kResultOk && size > 0;
            if (attrs->getBinary("settings", settings, settingsSize) == Steinberg::kResultOk &&
                settingsSize == sizeof(PieceSettings) && (!hasPiece || size == sizeof(Piece))) {
                if (hasPiece)
                    std::memcpy(&savedPiece_, data, size);
                else
                    savedPiece_.passageCount = savedPiece_.entryCount = 0;
                const int32_t idx = pieceSlot_.writeSlot();
                auto& payload = pieceSlot_.slots[idx];
                payload.piece = savedPiece_;
                payload.hasSettings = true;
                std::memcpy(&payload.settings, settings, settingsSize);
                payload.number = ++wholesSent_;
                if (pieceSlot_.commit(idx))
                    handshakeDrops_.piece.fetch_add(1, std::memory_order_relaxed);
            }
        }
        return Steinberg::kResultOk;
    }

    if (Steinberg::FIDStringsEqual(message->getMessageID(), "PieceSettingsUpdate")) {
        if (auto* attrs = message->getAttributes()) {
            const void* data = nullptr;
            Steinberg::uint32 size = 0;
            if (attrs->getBinary("settings", data, size) == Steinberg::kResultOk && size == sizeof(PieceSettings)) {
                const int32_t idx = pieceSettingsSlot_.writeSlot();
                auto& payload = pieceSettingsSlot_.slots[idx];
                payload.after = wholesSent_;
                std::memcpy(&payload.settings, data, size);
                if (pieceSettingsSlot_.commit(idx))
                    handshakeDrops_.pieceSettings.fetch_add(1, std::memory_order_relaxed);
            }
        }
        return Steinberg::kResultOk;
    }

    if (Steinberg::FIDStringsEqual(message->getMessageID(), "CellSizesUpdate")) {
        if (auto* attrs = message->getAttributes()) {
            Steinberg::int64 laneIndex = 0;
            const void* data = nullptr;
            Steinberg::uint32 size = 0;
            if (attrs->getInt("lane", laneIndex) == Steinberg::kResultOk &&
                attrs->getBinary("sizes", data, size) == Steinberg::kResultOk && laneIndex >= 0 &&
                laneIndex < kMaxLanes && size == sizeof(PendingCellSizes::sizes)) {
                const int32_t idx = cellSizesSlot_.writeSlot();
                auto& payload = cellSizesSlot_.slots[idx];
                payload.after = wholesSent_;
                payload.laneIndex = static_cast<int>(laneIndex);
                std::memcpy(payload.sizes.data(), data, size);
                if (cellSizesSlot_.commit(idx))
                    handshakeDrops_.cellSizes.fetch_add(1, std::memory_order_relaxed);
            }
        }
        return Steinberg::kResultOk;
    }

    if (Steinberg::FIDStringsEqual(message->getMessageID(), "TimelinePatternUpdate")) {
        if (auto* attrs = message->getAttributes()) {
            Steinberg::int64 laneIndex = 0;
            Steinberg::int64 patLen = 0;
            const void* data = nullptr;
            Steinberg::uint32 size = 0;
            if (attrs->getInt("lane", laneIndex) == Steinberg::kResultOk &&
                attrs->getInt("patLen", patLen) == Steinberg::kResultOk &&
                attrs->getBinary("pattern", data, size) == Steinberg::kResultOk && laneIndex >= 0 &&
                laneIndex < kMaxLanes && size == sizeof(PendingTimelinePattern::pattern)) {
                const int32_t idx = timelineSlot_.writeSlot();
                auto& payload = timelineSlot_.slots[idx];
                payload.after = wholesSent_;
                payload.laneIndex = static_cast<int>(laneIndex);
                payload.patternLength = static_cast<int>(patLen);
                std::memcpy(payload.pattern.data(), data, size);
                if (timelineSlot_.commit(idx))
                    handshakeDrops_.timeline.fetch_add(1, std::memory_order_relaxed);
            }
        }
        return Steinberg::kResultOk;
    }

    if (Steinberg::FIDStringsEqual(message->getMessageID(), "MicroTimingUpdate")) {
        if (auto* attrs = message->getAttributes()) {
            Steinberg::int64 laneIndex = 0;
            const void* data = nullptr;
            Steinberg::uint32 size = 0;
            if (attrs->getInt("lane", laneIndex) == Steinberg::kResultOk &&
                attrs->getBinary("timing", data, size) == Steinberg::kResultOk && laneIndex >= 0 &&
                laneIndex < kMaxLanes && size == sizeof(PendingMicroTiming::timingMs)) {
                const int32_t idx = microTimingSlot_.writeSlot();
                auto& payload = microTimingSlot_.slots[idx];
                payload.after = wholesSent_;
                payload.laneIndex = static_cast<int>(laneIndex);
                std::memcpy(payload.timingMs.data(), data, size);
                if (microTimingSlot_.commit(idx))
                    handshakeDrops_.microTiming.fetch_add(1, std::memory_order_relaxed);
            }
        }
        return Steinberg::kResultOk;
    }

    if (Steinberg::FIDStringsEqual(message->getMessageID(), "EnvelopeUpdate")) {
        if (auto* attrs = message->getAttributes()) {
            Steinberg::int64 laneIndex = 0;
            Steinberg::int64 envIdx = 0;
            Steinberg::int64 activeVal = 1;
            const void* data = nullptr;
            Steinberg::uint32 size = 0;
            if (attrs->getInt("lane", laneIndex) == Steinberg::kResultOk &&
                attrs->getInt("envIdx", envIdx) == Steinberg::kResultOk &&
                attrs->getBinary("envelope", data, size) == Steinberg::kResultOk && laneIndex >= 0 &&
                laneIndex < kMaxLanes && envIdx >= 0 && envIdx < kMaxEnvelopesPerLane &&
                size == sizeof(PendingEnvelope::envelope)) {
                const int32_t idx = envelopeSlot_.writeSlot();
                auto& payload = envelopeSlot_.slots[idx];
                payload.after = wholesSent_;
                payload.laneIndex = static_cast<int>(laneIndex);
                payload.envelopeIndex = static_cast<int>(envIdx);
                std::memcpy(&payload.envelope, data, size);
                attrs->getInt("active", activeVal);
                payload.active = (activeVal != 0);
                if (envelopeSlot_.commit(idx))
                    handshakeDrops_.envelope.fetch_add(1, std::memory_order_relaxed);
            }
        }
        return Steinberg::kResultOk;
    }

    if (Steinberg::FIDStringsEqual(message->getMessageID(), "AccentMaskUpdate")) {
        if (auto* attrs = message->getAttributes()) {
            Steinberg::int64 laneIndex = 0;
            const void* data = nullptr;
            Steinberg::uint32 size = 0;
            if (attrs->getInt("lane", laneIndex) == Steinberg::kResultOk &&
                attrs->getBinary("accents", data, size) == Steinberg::kResultOk && laneIndex >= 0 &&
                laneIndex < kMaxLanes && size == sizeof(PendingAccentMask::steps)) {
                const int32_t idx = accentMaskSlot_.writeSlot();
                auto& payload = accentMaskSlot_.slots[idx];
                payload.after = wholesSent_;
                payload.laneIndex = static_cast<int>(laneIndex);
                std::memcpy(payload.steps.data(), data, size);
                if (accentMaskSlot_.commit(idx))
                    handshakeDrops_.accentMask.fetch_add(1, std::memory_order_relaxed);
            }
        }
        return Steinberg::kResultOk;
    }

    // M051 S08: WebUI arm/reset actions. notify() runs on the message thread, so
    // we only latch an atomic command; process() applies it on the audio thread
    // (no captureBuffer_/state mutation from this thread).
    if (Steinberg::FIDStringsEqual(message->getMessageID(), "ArmCapture")) {
        captureCommand_.store(1, std::memory_order_release);
        return Steinberg::kResultOk;
    }
    if (Steinberg::FIDStringsEqual(message->getMessageID(), "ResetCapture")) {
        captureCommand_.store(2, std::memory_order_release);
        return Steinberg::kResultOk;
    }

    if (Steinberg::FIDStringsEqual(message->getMessageID(), "RequestMidiExport")) {
        if (exportReady_.load(std::memory_order_acquire)) {
            std::sort(exportEvents_.begin(), exportEvents_.begin() + exportEventCount_,
                      [](const NoteEvent& a, const NoteEvent& b) { return a.ppqPosition < b.ppqPosition; });

            double ppqOffset = (exportEventCount_ > 0) ? exportEvents_[0].ppqPosition : 0.0;
            // Format-1 multi-track export. The legacy capture path only has raw
            // NoteEvents (no LaneConfig), so it passes no namer: writeMultiTrackSMF
            // falls back to "Lane N" per distinct laneIndex.
            auto smf = writeMultiTrackSMF(exportEvents_.data(), exportEventCount_, exportTempo_, ppqOffset);

            if (auto* reply = allocateMessage()) { // RT-SAFE-OK: notify() runs on message thread
                reply->setMessageID("MidiExportData");
                if (auto* attrs = reply->getAttributes()) {
                    attrs->setBinary("smf", smf.data(), static_cast<Steinberg::uint32>(smf.size()));
                }
                sendMessage(reply); // RT-SAFE-OK: notify() runs on message thread
                reply->release();
            }

            exportReady_.store(false, std::memory_order_release);
        }
        return Steinberg::kResultOk;
    }

    return AudioEffect::notify(message);
}

// region:get-set-state
// Invariant: stateSnapshot_ is publishable after setActive(true) — see processor.cpp setActive; audit trail M046 S01
// T03
Steinberg::tresult PLUGIN_API PolyProcessor::getState(Steinberg::IBStream* state) {
    if (!state)
        return Steinberg::kInvalidArgument;

    auto write = [state](const void* data, size_t size) -> bool {
        Steinberg::int32 written;
        return state->write(const_cast<void*>(data), static_cast<Steinberg::int32>(size), &written) ==
               Steinberg::kResultOk;
    };

    if (!snapshotReady_.load(std::memory_order_acquire))
        return Steinberg::kResultFalse;
    // The piece is not in the snapshot. This thread has the copy it last sent.
    const Piece* piece = savedPiece_.entryCount > 0 ? &savedPiece_ : nullptr;
    auto result = writeSceneState(write, stateSnapshot_, kCurrentStateVersion, piece) ? Steinberg::kResultOk
                                                                                      : Steinberg::kResultFalse;
    snapshotReady_.store(false, std::memory_order_release);
    return result;
}

Steinberg::tresult PLUGIN_API PolyProcessor::setState(Steinberg::IBStream* state) {
    if (!state)
        return Steinberg::kInvalidArgument;

    auto read = [state](void* data, size_t size) -> bool {
        Steinberg::int32 bytesRead = 0;
        return state->read(data, static_cast<Steinberg::int32>(size), &bytesRead) == Steinberg::kResultOk &&
               static_cast<size_t>(bytesRead) == size;
    };

    // M046 S03 P4: read into the reserved (safe) slot and atomically publish.
    // Two back-to-back setState calls with no process() between now count the
    // displaced publish via handshakeDrops_.state instead of silently overwriting.
    const int32_t idx = stateSlot_.writeSlot();
    const int32_t pieceIdx = pieceSlot_.writeSlot();
    auto& pending = pieceSlot_.slots[pieceIdx];
    if (!readSceneState(read, stateSlot_.slots[idx].scenes, &pending.piece))
        return Steinberg::kResultFalse;
    savedPiece_ = pending.piece;
    stateSlot_.slots[idx].number = ++wholesSent_;
    pending.number = wholesSent_;
    pending.hasSettings = false;
    // The piece goes first, so whoever sees this project's scenes can also see its piece.
    if (pieceSlot_.commit(pieceIdx))
        handshakeDrops_.piece.fetch_add(1, std::memory_order_relaxed);
    if (stateSlot_.commit(idx))
        handshakeDrops_.state.fetch_add(1, std::memory_order_relaxed);
    return Steinberg::kResultOk;
}
// endregion:get-set-state

} // namespace poly
