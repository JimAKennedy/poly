// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2024-2026 Jim Kennedy
#pragma once

#include <cstddef>
#include <cstdint>

#include "poly/types.h"

namespace poly {

// region:state-version
static constexpr int32_t kCurrentStateVersion = 23;
// M068 S03: v16 switched the pattern generator from the retired Bresenham
// distribution (`(i*k) mod n < k`) to Bjorklund. Lanes saved before v16 carry a
// rotation authored against the old generator; readLaneConfig migrates each
// non-timeline lane by euclideanMigrationDelta so playback stays byte-identical.
static constexpr int32_t kBjorklundGeneratorStateVersion = 16;
// M034 S01: v17 appended LaneConfig.fillEveryNBars (bar-gated fill activation).
// writeLaneConfig emits it under `bodyVersion >= 17`; readLaneConfig reads it
// under `version >= 17`, so pre-v17 states load with fillEveryNBars defaulting
// to 0 (fill inert), preserving byte-identical playback.
static constexpr int32_t kFillEveryNBarsStateVersion = 17;
// M034 S03: v18 appended LaneConfig.laneSeed (uint64) + seedLocked (bool) for
// per-lane seed locks. writeLaneConfig emits them under `bodyVersion >= 18`;
// readLaneConfig reads them under `version >= 18`, so pre-v18 states load with
// laneSeed=0 / seedLocked=false — laneEffectiveSeed then returns the global seed
// and playback stays byte-identical to a pre-lock preset.
static constexpr int32_t kLaneSeedLockStateVersion = 18;

// M002 S01 (EC06): kotekanMode and kotekanOverlap. A pre-v19 state carries
// neither byte, and the struct defaults -- NyogCag with no overlap -- are
// exactly the strict complement it played before, so the migration is lossless
// by construction rather than by conversion.
static constexpr int32_t kKotekanModeStateVersion = 19;

// M003 S01 (EC08): subdivisionProfile and profileCount. A pre-v20 state carries
// neither, and profileCount == 0 is exactly the even grid it played before, so
// the migration is lossless by construction rather than by conversion. Only the
// first profileCount entries are written, preceded by the count, so a lane with
// no profile costs four bytes rather than 260.
static constexpr int32_t kSubdivisionProfileStateVersion = 20;

// M001 S01/S02 (GP01, GP02, guide-parity): swingMode and humanizeMode. One
// version for both, because they ship in the same milestone and no state a
// reader could hold carries one without the other. A pre-v21 state carries
// neither byte, and the defaults -- Fixed swing, white-noise humanize -- are
// exactly the behaviour it played, so the migration is lossless by construction
// rather than by conversion.
static constexpr int32_t kFeelModeStateVersion = 21;

// M003 S01 (GP07, guide-parity): noteSequence and noteSequenceLength. A pre-v22
// state carries neither, and length 0 is the single-pitch behaviour it played,
// so the migration is lossless by construction rather than by conversion. Only
// the first noteSequenceLength entries are written, preceded by the count, so a
// lane without a sequence costs four bytes rather than sixty-four.
static constexpr int32_t kNoteSequenceStateVersion = 22;
// groove-spec-v2 M003/S01: v23 appended the piece and its settings to the end of a
// SceneState. Lanes and envelopes did not change. An older state loads with no piece and
// the scenes chosen, which is how it played.
static constexpr int32_t kPieceStateVersion = 23;
// endregion:state-version

// --- Envelope serialization helpers ---
//
// Split out from state_io.h (M049 S08, E9) so state_io_read_lane.h /
// state_io_write_lane.h can include it directly and become self-contained.
// Before the split, the lane headers called writeEnvelope/readEnvelope
// without including any header that declared them — they only compiled
// because state_io.h defined the helpers, closed the namespace, and
// included the lane headers mid-file. That inclusion-order dependency
// made the lane headers fragile and unusable in isolation.

template <typename WriteFn>
[[nodiscard]] bool writeEnvelope(WriteFn&& write, const Envelope& env, int32_t version = kCurrentStateVersion) {
    auto target = static_cast<uint8_t>(env.target);
    if (!write(&target, sizeof(target)))
        return false;
    if (!write(&env.periodBars, sizeof(env.periodBars)))
        return false;
    auto shape = static_cast<uint8_t>(env.shape);
    if (!write(&shape, sizeof(shape)))
        return false;
    if (!write(&env.depth, sizeof(env.depth)))
        return false;
    if (!write(&env.phaseOffset, sizeof(env.phaseOffset)))
        return false;
    // v2 added curvature + step list. Mirror readEnvelope's version gate so
    // writeGrooveStateBody(bodyVersion=1) produces bytes readGrooveStateBody(v=1)
    // can align. (E5, M049 S05.)
    if (version >= 2) {
        if (!write(&env.curvature, sizeof(env.curvature)))
            return false;
        if (!write(&env.stepCount, sizeof(env.stepCount)))
            return false;
        for (int s = 0; s < kMaxStepListEntries; ++s) {
            if (!write(&env.stepValues[static_cast<size_t>(s)], sizeof(float)))
                return false;
        }
    }
    return true;
}

template <typename ReadFn> [[nodiscard]] bool readEnvelope(ReadFn&& read, Envelope& env, int32_t version) {
    uint8_t target = 0;
    if (!read(&target, sizeof(target)))
        return false;
    env.target = static_cast<EnvTarget>(target);
    if (!read(&env.periodBars, sizeof(env.periodBars)))
        return false;
    uint8_t shape = 0;
    if (!read(&shape, sizeof(shape)))
        return false;
    env.shape = static_cast<Shape>(shape);
    if (!read(&env.depth, sizeof(env.depth)))
        return false;
    if (!read(&env.phaseOffset, sizeof(env.phaseOffset)))
        return false;
    if (version >= 2) {
        if (!read(&env.curvature, sizeof(env.curvature)))
            return false;
        if (!read(&env.stepCount, sizeof(env.stepCount)))
            return false;
        for (int s = 0; s < kMaxStepListEntries; ++s) {
            if (!read(&env.stepValues[static_cast<size_t>(s)], sizeof(float)))
                return false;
        }
    }
    return true;
}

} // namespace poly
