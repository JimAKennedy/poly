// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2024-2026 Jim Kennedy
// M068 S03 (T03): Round-trip saved-state migration test.
//
// S02 replaced the retired Bresenham pattern generator (step i pulses iff
// `(i*k) mod n < k`) with Bjorklund. S03 (T01) bumped kStateVersion to 16 and
// made readLaneConfig migrate every non-timeline lane of a pre-v16 state by
// `euclideanMigrationDelta`, so a project saved under the old generator plays
// byte-identically under the new one.
//
// This suite proves that end-to-end: it captures a pre-switch (v15) saved-state
// fixture, loads it through the real readSceneState path (which triggers the
// migration), and asserts the migrated state produces the exact pattern — and
// byte-identical NoteEvent output — that the pre-switch engine produced.
//
// Why the fixture is generated in-test rather than committed as a binary blob:
// the v15 and v16 wire formats are byte-identical (writeLaneConfig has no
// `>= 16` branch — the only v16 change is the read-time rotation migration), so
// serializing the current format and stamping the version int to 15 yields a
// faithful pre-switch fixture. Generating it in-test keeps the fixture
// deterministic, git-tracked, and free of the host-endianness hazards a
// committed binary blob would carry.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include "poly/euclidean.h"
#include "poly/offline_render.h"
#include "poly/piece.h"
#include "poly/presets.h"
#include "poly/sanitize.h"
#include "poly/scene.h"
#include "poly/state_io.h"
#include "poly/state_io_envelope.h"
#include "poly/types.h"

using namespace poly;

namespace {

// The retired rotation-0 generator, reproduced here so the test's reference is
// independent of the engine (legacyBresenham is file-local in euclidean.cpp and
// deliberately not exported). Mirrors euclidean.cpp's documented legacy formula.
std::array<bool, kMaxSteps> legacyBresenham(int k, int n) {
    std::array<bool, kMaxSteps> out{};
    if (n <= 0 || k <= 0)
        return out;
    if (n > kMaxSteps)
        n = kMaxSteps;
    if (k >= n) {
        for (int i = 0; i < n; ++i)
            out[static_cast<size_t>(i)] = true;
        return out;
    }
    for (int i = 0; i < n; ++i)
        out[static_cast<size_t>(i)] = ((i * k) % n) < k;
    return out;
}

// Right-shift a rotation-0 base pattern by `rotation`, matching euclidean()'s
// wrapping-slice rotation convention. The pre-switch engine rendered the legacy
// base shifted this same way, so `legacyBresenham(k,n) >> rotation` is exactly
// what the retired engine played for a lane with that (k, n, rotation).
std::array<bool, kMaxSteps> rotateRight(const std::array<bool, kMaxSteps>& base, int n, int rotation) {
    std::array<bool, kMaxSteps> out{};
    if (n <= 0)
        return out;
    for (int i = 0; i < n; ++i)
        out[static_cast<size_t>(i)] = base[static_cast<size_t>(((i - rotation) % n + n) % n)];
    return out;
}

// Serialize a SceneState at a chosen wire version. writeSceneState emits the
// version stamp and every body exactly as that version's writer would, so a
// pre-v17 fixture genuinely omits the fillEveryNBars byte (rather than carrying
// current-format bytes under an old stamp, which would misalign the reader).
std::vector<uint8_t> serializeSceneAsVersion(const SceneState& scene, int32_t version) {
    std::vector<uint8_t> bytes;
    const bool ok = writeSceneState(
        [&bytes](const void* data, size_t size) {
            const auto* p = static_cast<const uint8_t*>(data);
            bytes.insert(bytes.end(), p, p + size);
            return true;
        },
        scene, version);
    EXPECT_TRUE(ok) << "writeSceneState failed";
    EXPECT_GE(bytes.size(), sizeof(int32_t));
    return bytes;
}

// Read a serialized blob back through the production readSceneState path (which
// applies the migration for pre-v16 versions and sanitizes).
SceneState deserializeScene(const std::vector<uint8_t>& bytes) {
    SceneState scene{};
    size_t pos = 0;
    const bool ok = readSceneState(
        [&bytes, &pos](void* data, size_t size) {
            if (pos + size > bytes.size())
                return false;
            std::copy(bytes.begin() + static_cast<std::ptrdiff_t>(pos),
                      bytes.begin() + static_cast<std::ptrdiff_t>(pos + size), static_cast<uint8_t*>(data));
            pos += size;
            return true;
        },
        scene);
    EXPECT_TRUE(ok) << "readSceneState failed";
    return scene;
}

// A minimal single-lane scene mirroring offline_render_tests' deterministic
// scene: probability 1, no mutation/humanize/spread, neutral macros — so the
// emitted NoteEvent stream is a pure function of the lane's step pattern.
SceneState makeSingleEuclideanLane(int k, int n, int rotation) {
    SceneState scene{};
    scene.select = SceneSelect::A;
    GrooveState& g = scene.sceneA;
    g.activeLaneCount = 1;
    g.seed = 42;

    LaneConfig& lane = g.lanes[0];
    lane.id = 0;
    lane.midiNote = 36;
    lane.cycle = {.steps = n, .subdivision = 8};
    lane.hitCount = k;
    lane.rotation = rotation;
    lane.baseVelocity = 100;
    lane.probability = 1.0f;
    lane.mutationRate = 0.0f;
    lane.emphasisProb = 1.0f;
    lane.velocitySpread = 0.0f;
    lane.ghostFloor = 0;
    lane.active = true;
    return scene;
}

} // namespace

// --- Headline: pre-switch fixture yields byte-identical NoteEvent output ------

// A v15 fixture with a non-rotation-invariant lane (delta != 0, so the migration
// actually moves the rotation) must, after loading, render a NoteEvent stream
// byte-identical to what the retired Bresenham engine produced for that lane.
// The reference is injected independently via a timeline lane carrying the
// legacy pattern verbatim, so the comparison does not go through the same
// generator it is validating.
TEST(StateMigration, PreSwitchFixtureProducesByteIdenticalOutput) {
    constexpr int k = 5, n = 8, r0 = 1; // delta(5,8) == 2 (verified), so migration is exercised

    // Forge and load the pre-switch fixture.
    const SceneState authored = makeSingleEuclideanLane(k, n, r0);
    const auto fixture = serializeSceneAsVersion(authored, /*version=*/kBjorklundGeneratorStateVersion - 1);
    const SceneState migrated = deserializeScene(fixture);

    // The migration must have moved the rotation by a non-zero delta.
    const int delta = euclideanMigrationDelta(k, n);
    ASSERT_NE(delta, 0) << "chosen case must exercise a real rotation shift";
    EXPECT_EQ(migrated.sceneA.lanes[0].rotation, (r0 + delta) % n);

    // Reference = the legacy pattern the pre-switch engine played, injected as a
    // timeline lane (generator-independent) with all other fields identical.
    const std::array<bool, kMaxSteps> legacy = rotateRight(legacyBresenham(k, n), n, r0);
    SceneState reference = makeSingleEuclideanLane(k, n, r0);
    LaneConfig& refLane = reference.sceneA.lanes[0];
    refLane.timeline = true;
    refLane.fixedPatternLength = n;
    refLane.fixedPattern = legacy;
    // Route the reference through the same read+sanitize path (v16, no migration)
    // so any normalization applies symmetrically to both scenes.
    const SceneState referenceLoaded =
        deserializeScene(serializeSceneAsVersion(reference, kBjorklundGeneratorStateVersion));

    const auto migratedSmf = renderPatternToSMF(migrated, /*bars=*/4, /*tempo=*/120.0);
    const auto referenceSmf = renderPatternToSMF(referenceLoaded, /*bars=*/4, /*tempo=*/120.0);

    ASSERT_FALSE(migratedSmf.empty());
    EXPECT_EQ(migratedSmf, referenceSmf) << "migrated fixture must render byte-identically to the pre-switch engine";

    // Guard against a vacuous pass: the UNmigrated (v16) reading of the same
    // bytes — i.e. Bjorklund at the raw saved rotation — must differ, proving the
    // migration is what produces the match.
    const auto rawV16 = serializeSceneAsVersion(authored, kBjorklundGeneratorStateVersion);
    const SceneState unmigrated = deserializeScene(rawV16);
    const auto unmigratedSmf = renderPatternToSMF(unmigrated, 4, 120.0);
    EXPECT_NE(unmigratedSmf, referenceSmf) << "without migration the new generator must NOT match the legacy pattern";
}

// --- Robust sweep: every migrated lane reproduces the pre-switch pattern ------

// Exhaustively pins the migration's core guarantee at the pattern level for
// every (k, n, rotation) a lane can carry: after loading a v15 fixture, the new
// generator at the migrated rotation reproduces the exact legacy pattern the
// retired engine drew, byte-for-byte. Independent reference (inline Bresenham).
TEST(StateMigration, EveryLaneMigratesToPreSwitchPattern) {
    for (int n = 2; n <= 16; ++n) {
        for (int k = 1; k < n; ++k) {
            for (int r0 = 0; r0 < n; ++r0) {
                const SceneState authored = makeSingleEuclideanLane(k, n, r0);
                const auto fixture = serializeSceneAsVersion(authored, kBjorklundGeneratorStateVersion - 1);
                const SceneState migrated = deserializeScene(fixture);

                std::array<bool, kMaxSteps> enginePattern{};
                euclidean(k, n, migrated.sceneA.lanes[0].rotation, enginePattern);
                const std::array<bool, kMaxSteps> legacy = rotateRight(legacyBresenham(k, n), n, r0);

                for (int s = 0; s < n; ++s) {
                    ASSERT_EQ(enginePattern[static_cast<size_t>(s)], legacy[static_cast<size_t>(s)])
                        << "mismatch at k=" << k << " n=" << n << " r0=" << r0 << " step=" << s;
                }
            }
        }
    }
}

// --- Negative / boundary surface (Q7) -----------------------------------------

// Timeline lanes carry an explicit fixedPattern that is immune to the generator
// swap, so the migration must leave their rotation untouched even in a v15 state.
TEST(StateMigration, TimelineLaneRotationNotMigrated) {
    SceneState authored = makeSingleEuclideanLane(/*k=*/5, /*n=*/8, /*rotation=*/1);
    LaneConfig& lane = authored.sceneA.lanes[0];
    lane.timeline = true;
    lane.fixedPatternLength = 8;
    lane.fixedPattern = {true, false, true, false, false, true, false, true};

    const auto fixture = serializeSceneAsVersion(authored, kBjorklundGeneratorStateVersion - 1);
    const SceneState migrated = deserializeScene(fixture);

    EXPECT_EQ(migrated.sceneA.lanes[0].rotation, 1) << "timeline lane rotation must not be migrated";
}

// A current-version (v16) state carries a rotation already authored against
// Bjorklund; the version branch must NOT re-apply the delta.
TEST(StateMigration, CurrentVersionStateNotMigrated) {
    const SceneState authored = makeSingleEuclideanLane(/*k=*/5, /*n=*/8, /*rotation=*/1);
    const auto blob = serializeSceneAsVersion(authored, kBjorklundGeneratorStateVersion);
    const SceneState loaded = deserializeScene(blob);

    EXPECT_EQ(loaded.sceneA.lanes[0].rotation, 1) << "v16 state must load its rotation verbatim";
}

// A saturated lane (k >= n) fires every step regardless of rotation, so the
// migration delta is 0 and the rotation is left unchanged.
TEST(StateMigration, SaturatedLaneRotationUnchanged) {
    const int n = 6, r0 = 3;
    ASSERT_EQ(euclideanMigrationDelta(/*k=*/n, n), 0);
    const SceneState authored = makeSingleEuclideanLane(/*k=*/n, n, r0);
    const auto fixture = serializeSceneAsVersion(authored, kBjorklundGeneratorStateVersion - 1);
    const SceneState migrated = deserializeScene(fixture);

    EXPECT_EQ(migrated.sceneA.lanes[0].rotation, r0) << "saturated lane rotation must be delta-0 (unchanged)";
}

// --- M034 S01 (T02): fillEveryNBars serialization (v17) ------------------------

// fillEveryNBars round-trips through a current-version (v17) save/reload for both
// scenes and every lane slot, so a fill-configured project reopens with fill
// active exactly as authored.
TEST(StateMigration, FillEveryNBarsRoundTripsAtCurrentVersion) {
    SceneState authored{};
    authored.select = SceneSelect::A;
    authored.sceneA.activeLaneCount = kMaxLanes;
    authored.sceneB.activeLaneCount = kMaxLanes;
    // Distinct per-lane values (including 0) prove each slot serializes its own.
    for (int i = 0; i < kMaxLanes; ++i) {
        authored.sceneA.lanes[static_cast<size_t>(i)].id = i;
        authored.sceneA.lanes[static_cast<size_t>(i)].fillEveryNBars = i * 3; // 0,3,6,...
        authored.sceneB.lanes[static_cast<size_t>(i)].id = i;
        authored.sceneB.lanes[static_cast<size_t>(i)].fillEveryNBars = i + 1; // 1,2,3,...
    }

    const auto blob = serializeSceneAsVersion(authored, kFillEveryNBarsStateVersion);
    const SceneState loaded = deserializeScene(blob);

    for (int i = 0; i < kMaxLanes; ++i) {
        EXPECT_EQ(loaded.sceneA.lanes[static_cast<size_t>(i)].fillEveryNBars, i * 3)
            << "sceneA lane " << i << " fillEveryNBars must round-trip";
        EXPECT_EQ(loaded.sceneB.lanes[static_cast<size_t>(i)].fillEveryNBars, i + 1)
            << "sceneB lane " << i << " fillEveryNBars must round-trip";
    }
}

// A pre-v17 preset carries no fillEveryNBars byte. It must still load, and every
// lane must default fillEveryNBars to 0 (fill inert) — the backward-compat guard.
TEST(StateMigration, PreV17StateDefaultsFillEveryNBarsToZero) {
    SceneState authored{};
    authored.select = SceneSelect::A;
    authored.sceneA.activeLaneCount = kMaxLanes;
    authored.sceneB.activeLaneCount = kMaxLanes;
    // Author a non-zero fill value; a genuine v16 blob must not carry it, so the
    // reloaded state must fall back to the struct default of 0.
    for (int i = 0; i < kMaxLanes; ++i) {
        authored.sceneA.lanes[static_cast<size_t>(i)].id = i;
        authored.sceneA.lanes[static_cast<size_t>(i)].fillEveryNBars = 4;
        authored.sceneB.lanes[static_cast<size_t>(i)].id = i;
        authored.sceneB.lanes[static_cast<size_t>(i)].fillEveryNBars = 4;
    }

    const auto v16Blob = serializeSceneAsVersion(authored, kFillEveryNBarsStateVersion - 1);
    const SceneState loaded = deserializeScene(v16Blob);

    for (int i = 0; i < kMaxLanes; ++i) {
        EXPECT_EQ(loaded.sceneA.lanes[static_cast<size_t>(i)].fillEveryNBars, 0)
            << "sceneA lane " << i << " must default fillEveryNBars=0 for a pre-v17 state";
        EXPECT_EQ(loaded.sceneB.lanes[static_cast<size_t>(i)].fillEveryNBars, 0)
            << "sceneB lane " << i << " must default fillEveryNBars=0 for a pre-v17 state";
    }
}

// Negative / out-of-range surface (Q7): sanitizeSceneState clamps a corrupt
// fillEveryNBars to [0, 1024] so the barIndex % fillEveryNBars gate in the render
// path can never see a negative divisor.
TEST(StateMigration, CorruptFillEveryNBarsIsSanitized) {
    SceneState authored{};
    authored.select = SceneSelect::A;
    authored.sceneA.activeLaneCount = 1;
    authored.sceneA.lanes[0].id = 0;
    authored.sceneA.lanes[0].fillEveryNBars = -7; // must clamp up to 0
    authored.sceneA.lanes[1].id = 1;
    authored.sceneA.lanes[1].fillEveryNBars = 999999; // must clamp down to 1024

    const auto blob = serializeSceneAsVersion(authored, kFillEveryNBarsStateVersion);
    const SceneState loaded = deserializeScene(blob); // readSceneState sanitizes

    EXPECT_EQ(loaded.sceneA.lanes[0].fillEveryNBars, 0) << "negative fillEveryNBars must clamp to 0";
    EXPECT_EQ(loaded.sceneA.lanes[1].fillEveryNBars, 1024) << "oversized fillEveryNBars must clamp to 1024";
}

// --- M034 S03 (T02): laneSeed + seedLocked serialization (v18) -----------------

// laneSeed and seedLocked round-trip through a current-version (v18) save/reload
// for both scenes and every lane slot, so a project with per-lane seed locks
// reopens with each locked lane pinned to its preserved seed exactly as authored.
TEST(StateMigration, LaneSeedLockRoundTripsAtCurrentVersion) {
    SceneState authored{};
    authored.select = SceneSelect::A;
    authored.sceneA.activeLaneCount = kMaxLanes;
    authored.sceneB.activeLaneCount = kMaxLanes;
    // Distinct per-lane values prove each slot serializes its own laneSeed, and
    // alternating seedLocked proves the flag travels independently of the seed.
    for (int i = 0; i < kMaxLanes; ++i) {
        authored.sceneA.lanes[static_cast<size_t>(i)].id = i;
        authored.sceneA.lanes[static_cast<size_t>(i)].laneSeed = 0x1000ULL + static_cast<uint64_t>(i);
        authored.sceneA.lanes[static_cast<size_t>(i)].seedLocked = (i % 2 == 0);
        authored.sceneB.lanes[static_cast<size_t>(i)].id = i;
        authored.sceneB.lanes[static_cast<size_t>(i)].laneSeed = 0xABCDEF00ULL + static_cast<uint64_t>(i);
        authored.sceneB.lanes[static_cast<size_t>(i)].seedLocked = (i % 2 == 1);
    }

    const auto blob = serializeSceneAsVersion(authored, kLaneSeedLockStateVersion);
    const SceneState loaded = deserializeScene(blob);

    for (int i = 0; i < kMaxLanes; ++i) {
        EXPECT_EQ(loaded.sceneA.lanes[static_cast<size_t>(i)].laneSeed, 0x1000ULL + static_cast<uint64_t>(i))
            << "sceneA lane " << i << " laneSeed must round-trip";
        EXPECT_EQ(loaded.sceneA.lanes[static_cast<size_t>(i)].seedLocked, (i % 2 == 0))
            << "sceneA lane " << i << " seedLocked must round-trip";
        EXPECT_EQ(loaded.sceneB.lanes[static_cast<size_t>(i)].laneSeed, 0xABCDEF00ULL + static_cast<uint64_t>(i))
            << "sceneB lane " << i << " laneSeed must round-trip";
        EXPECT_EQ(loaded.sceneB.lanes[static_cast<size_t>(i)].seedLocked, (i % 2 == 1))
            << "sceneB lane " << i << " seedLocked must round-trip";
    }
}

// A pre-v18 preset carries no laneSeed/seedLocked bytes. It must still load, and
// every lane must default laneSeed=0 / seedLocked=false. seedLocked defaulting to
// false is the critical backward-compat guard: an old preset must NEVER load with
// a lane accidentally locked, which would freeze that lane's RNG under a reroll.
TEST(StateMigration, PreV18StateDefaultsLaneSeedLockToDefaults) {
    SceneState authored{};
    authored.select = SceneSelect::A;
    authored.sceneA.activeLaneCount = kMaxLanes;
    authored.sceneB.activeLaneCount = kMaxLanes;
    // Author locked lanes with non-zero seeds; a genuine v17 blob must not carry
    // them, so the reloaded state must fall back to the struct defaults.
    for (int i = 0; i < kMaxLanes; ++i) {
        authored.sceneA.lanes[static_cast<size_t>(i)].id = i;
        authored.sceneA.lanes[static_cast<size_t>(i)].laneSeed = 0xDEAD0000ULL + static_cast<uint64_t>(i);
        authored.sceneA.lanes[static_cast<size_t>(i)].seedLocked = true;
        authored.sceneB.lanes[static_cast<size_t>(i)].id = i;
        authored.sceneB.lanes[static_cast<size_t>(i)].laneSeed = 0xBEEF0000ULL + static_cast<uint64_t>(i);
        authored.sceneB.lanes[static_cast<size_t>(i)].seedLocked = true;
    }

    const auto v17Blob = serializeSceneAsVersion(authored, kLaneSeedLockStateVersion - 1);
    const SceneState loaded = deserializeScene(v17Blob);

    for (int i = 0; i < kMaxLanes; ++i) {
        EXPECT_EQ(loaded.sceneA.lanes[static_cast<size_t>(i)].laneSeed, 0ULL)
            << "sceneA lane " << i << " must default laneSeed=0 for a pre-v18 state";
        EXPECT_FALSE(loaded.sceneA.lanes[static_cast<size_t>(i)].seedLocked)
            << "sceneA lane " << i << " must default seedLocked=false for a pre-v18 state";
        EXPECT_EQ(loaded.sceneB.lanes[static_cast<size_t>(i)].laneSeed, 0ULL)
            << "sceneB lane " << i << " must default laneSeed=0 for a pre-v18 state";
        EXPECT_FALSE(loaded.sceneB.lanes[static_cast<size_t>(i)].seedLocked)
            << "sceneB lane " << i << " must default seedLocked=false for a pre-v18 state";
    }
}

// Negative / boundary surface (Q7): a locked lane carrying laneSeed=0 (the
// struct default value stored under an explicit lock) must round-trip as locked,
// proving the seedLocked flag is serialized independently and is not inferred
// from a non-zero laneSeed. Conversely an unlocked lane with a non-zero laneSeed
// must round-trip as unlocked — the two fields never leak into each other.
TEST(StateMigration, LaneSeedLockFlagIsIndependentOfSeedValue) {
    SceneState authored{};
    authored.select = SceneSelect::A;
    authored.sceneA.activeLaneCount = 2;
    authored.sceneA.lanes[0].id = 0;
    authored.sceneA.lanes[0].laneSeed = 0;      // default seed value...
    authored.sceneA.lanes[0].seedLocked = true; // ...but explicitly locked
    authored.sceneA.lanes[1].id = 1;
    authored.sceneA.lanes[1].laneSeed = 0x9999ULL; // non-zero seed...
    authored.sceneA.lanes[1].seedLocked = false;   // ...but not locked

    const auto blob = serializeSceneAsVersion(authored, kLaneSeedLockStateVersion);
    const SceneState loaded = deserializeScene(blob);

    EXPECT_EQ(loaded.sceneA.lanes[0].laneSeed, 0ULL) << "lane 0 laneSeed stays 0";
    EXPECT_TRUE(loaded.sceneA.lanes[0].seedLocked) << "lane 0 must remain locked even with laneSeed=0";
    EXPECT_EQ(loaded.sceneA.lanes[1].laneSeed, 0x9999ULL) << "lane 1 laneSeed round-trips";
    EXPECT_FALSE(loaded.sceneA.lanes[1].seedLocked) << "lane 1 must remain unlocked even with a non-zero laneSeed";
}

// M002 S01 (EC06). kotekanMode and kotekanOverlap are state-only fields added
// at version 19, guarded exactly as fillEveryNBars (v17) and laneSeed (v18)
// are. Distinct per-lane values prove each slot serializes its own pair rather
// than one being written eight times.
TEST(StateMigration, KotekanModeRoundTripsAtCurrentVersion) {
    SceneState authored{};
    authored.select = SceneSelect::A;
    authored.sceneA.activeLaneCount = kMaxLanes;
    authored.sceneB.activeLaneCount = kMaxLanes;
    const KotekanMode cycleModes[3] = {KotekanMode::NyogCag, KotekanMode::Telu, KotekanMode::Empat};
    for (int i = 0; i < kMaxLanes; ++i) {
        auto& a = authored.sceneA.lanes[static_cast<size_t>(i)];
        auto& b = authored.sceneB.lanes[static_cast<size_t>(i)];
        a.id = i;
        a.cycle = {.steps = 16, .subdivision = 16};
        a.kotekanMode = cycleModes[i % 3];
        a.kotekanOverlap = i % 4;
        b.id = i;
        b.cycle = {.steps = 16, .subdivision = 16};
        b.kotekanMode = cycleModes[(i + 1) % 3];
        b.kotekanOverlap = (i + 2) % 4;
    }

    const auto blob = serializeSceneAsVersion(authored, kKotekanModeStateVersion);
    const SceneState loaded = deserializeScene(blob);

    for (int i = 0; i < kMaxLanes; ++i) {
        EXPECT_EQ(loaded.sceneA.lanes[static_cast<size_t>(i)].kotekanMode, cycleModes[i % 3])
            << "sceneA lane " << i << " kotekanMode must round-trip";
        EXPECT_EQ(loaded.sceneA.lanes[static_cast<size_t>(i)].kotekanOverlap, i % 4)
            << "sceneA lane " << i << " kotekanOverlap must round-trip";
        EXPECT_EQ(loaded.sceneB.lanes[static_cast<size_t>(i)].kotekanMode, cycleModes[(i + 1) % 3])
            << "sceneB lane " << i << " kotekanMode must round-trip";
        EXPECT_EQ(loaded.sceneB.lanes[static_cast<size_t>(i)].kotekanOverlap, (i + 2) % 4)
            << "sceneB lane " << i << " kotekanOverlap must round-trip";
    }
}

// A v18 state carries no kotekan-mode bytes. It must load as the strict
// complement with no overlap -- which is exactly what it played before this
// slice -- so the migration is lossless by construction rather than by
// conversion.
TEST(StateMigration, PreV19StateDefaultsKotekanModeToStrictComplement) {
    SceneState authored{};
    authored.select = SceneSelect::A;
    authored.sceneA.activeLaneCount = kMaxLanes;
    authored.sceneB.activeLaneCount = kMaxLanes;
    for (int i = 0; i < kMaxLanes; ++i) {
        authored.sceneA.lanes[static_cast<size_t>(i)].id = i;
        authored.sceneA.lanes[static_cast<size_t>(i)].kotekanMode = KotekanMode::Empat;
        authored.sceneA.lanes[static_cast<size_t>(i)].kotekanOverlap = 3;
    }

    const auto v18Blob = serializeSceneAsVersion(authored, kKotekanModeStateVersion - 1);
    const SceneState loaded = deserializeScene(v18Blob);

    for (int i = 0; i < kMaxLanes; ++i) {
        EXPECT_EQ(loaded.sceneA.lanes[static_cast<size_t>(i)].kotekanMode, KotekanMode::NyogCag)
            << "a pre-v19 state must load as the strict complement, lane " << i;
        EXPECT_EQ(loaded.sceneA.lanes[static_cast<size_t>(i)].kotekanOverlap, 0)
            << "a pre-v19 state must load with no structural overlap, lane " << i;
    }
}

// M003/S01 (EC08). A profile must survive a round trip, and a pre-v20 state
// must load as the even grid it played -- profileCount == 0 -- rather than as
// whatever the uninitialised array happens to hold.
TEST(StateMigration, SubdivisionProfileRoundTrips) {
    SceneState authored{};
    for (int i = 0; i < kMaxLanes; ++i) {
        auto& a = authored.sceneA.lanes[static_cast<size_t>(i)];
        a.profileCount = 4;
        a.subdivisionProfile[0] = 1.1f + static_cast<float>(i) * 0.01f;
        a.subdivisionProfile[1] = 0.9f;
        a.subdivisionProfile[2] = 0.95f;
        a.subdivisionProfile[3] = 1.05f;
    }

    const auto blob = serializeSceneAsVersion(authored, kSubdivisionProfileStateVersion);
    const SceneState loaded = deserializeScene(blob);

    for (int i = 0; i < kMaxLanes; ++i) {
        const auto& l = loaded.sceneA.lanes[static_cast<size_t>(i)];
        EXPECT_EQ(l.profileCount, 4) << "lane " << i << " profileCount must round-trip";
        EXPECT_FLOAT_EQ(l.subdivisionProfile[0], 1.1f + static_cast<float>(i) * 0.01f)
            << "lane " << i << " profile entry 0 must round-trip";
        EXPECT_FLOAT_EQ(l.subdivisionProfile[3], 1.05f) << "lane " << i << " profile entry 3 must round-trip";
    }
}

TEST(StateMigration, PreV20StateDefaultsToTheEvenGrid) {
    SceneState authored{};
    for (int i = 0; i < kMaxLanes; ++i) {
        auto& a = authored.sceneA.lanes[static_cast<size_t>(i)];
        a.profileCount = 4;
        a.subdivisionProfile[0] = 1.1f;
        a.subdivisionProfile[1] = 0.9f;
    }

    const auto v19Blob = serializeSceneAsVersion(authored, kSubdivisionProfileStateVersion - 1);
    const SceneState loaded = deserializeScene(v19Blob);

    for (int i = 0; i < kMaxLanes; ++i) {
        EXPECT_EQ(loaded.sceneA.lanes[static_cast<size_t>(i)].profileCount, 0)
            << "lane " << i << ": a pre-v20 state must load as the even grid";
    }
}

// M001/S01 task 5 (GP01, GP02). The feel modes must survive a save and reload.
// Neither was serialized when the slice first closed: a user setting
// tempo-adaptive swing, saving and reopening would have found it gone.
TEST(StateMigration, FeelModesRoundTrip) {
    SceneState authored{};
    for (int i = 0; i < kMaxLanes; ++i) {
        auto& a = authored.sceneA.lanes[static_cast<size_t>(i)];
        a.swingMode = (i % 2 == 0) ? SwingMode::TempoAdaptive : SwingMode::Fixed;
        a.humanizeMode = (i % 3 == 0) ? HumanizeMode::Correlated : HumanizeMode::WhiteNoise;
    }

    const auto blob = serializeSceneAsVersion(authored, kFeelModeStateVersion);
    const SceneState loaded = deserializeScene(blob);

    for (int i = 0; i < kMaxLanes; ++i) {
        const auto& want = authored.sceneA.lanes[static_cast<size_t>(i)];
        const auto& got = loaded.sceneA.lanes[static_cast<size_t>(i)];
        EXPECT_EQ(got.swingMode, want.swingMode) << "lane " << i << " swingMode must round-trip";
        EXPECT_EQ(got.humanizeMode, want.humanizeMode) << "lane " << i << " humanizeMode must round-trip";
    }
}

// A pre-v21 state carries neither byte. The defaults are the behaviour it
// played, so the migration is lossless by construction rather than by
// conversion -- the same shape as the kotekan and subdivision-profile bumps.
TEST(StateMigration, PreV21StateDefaultsToTheOldFeel) {
    SceneState authored{};
    for (int i = 0; i < kMaxLanes; ++i) {
        authored.sceneA.lanes[static_cast<size_t>(i)].swingMode = SwingMode::TempoAdaptive;
        authored.sceneA.lanes[static_cast<size_t>(i)].humanizeMode = HumanizeMode::Correlated;
    }

    const auto blob = serializeSceneAsVersion(authored, kFeelModeStateVersion - 1);
    const SceneState loaded = deserializeScene(blob);

    for (int i = 0; i < kMaxLanes; ++i) {
        EXPECT_EQ(loaded.sceneA.lanes[static_cast<size_t>(i)].swingMode, SwingMode::Fixed)
            << "lane " << i << ": a pre-v21 state must load as the fixed mapping";
        EXPECT_EQ(loaded.sceneA.lanes[static_cast<size_t>(i)].humanizeMode, HumanizeMode::WhiteNoise)
            << "lane " << i << ": a pre-v21 state must load as white-noise humanize";
    }
}

// M003/S01 task 3 (GP07). A note sequence must survive a save and reload.
//
// This task exists because M001/S01 shipped swingMode and humanizeMode
// unserialised and had to be reopened after it had already closed: its plan had
// no serialization task while its sibling's assumed one.
TEST(StateMigration, NoteSequenceRoundTrips) {
    SceneState authored{};
    for (int i = 0; i < kMaxLanes; ++i) {
        auto& a = authored.sceneA.lanes[static_cast<size_t>(i)];
        a.noteSequenceLength = 3;
        for (int n = 0; n < 3; ++n) {
            a.noteSequence[static_cast<size_t>(n)].pitch = static_cast<int16_t>(60 + i * 3 + n);
            a.noteSequence[static_cast<size_t>(n)].durationBeats = 0.25f * static_cast<float>(n + 1);
        }
    }

    const auto blob = serializeSceneAsVersion(authored, kNoteSequenceStateVersion);
    const SceneState loaded = deserializeScene(blob);

    for (int i = 0; i < kMaxLanes; ++i) {
        const auto& want = authored.sceneA.lanes[static_cast<size_t>(i)];
        const auto& got = loaded.sceneA.lanes[static_cast<size_t>(i)];
        ASSERT_EQ(got.noteSequenceLength, 3) << "lane " << i;
        for (int n = 0; n < 3; ++n) {
            EXPECT_EQ(got.noteSequence[static_cast<size_t>(n)].pitch, want.noteSequence[static_cast<size_t>(n)].pitch)
                << "lane " << i << " entry " << n << " pitch";
            EXPECT_FLOAT_EQ(got.noteSequence[static_cast<size_t>(n)].durationBeats,
                            want.noteSequence[static_cast<size_t>(n)].durationBeats)
                << "lane " << i << " entry " << n << " duration";
        }
    }
}

// A pre-v22 state carries no sequence bytes. Length 0 is the single-pitch
// behaviour it played, so the migration is lossless by construction.
TEST(StateMigration, PreV22StateLoadsAsSinglePitch) {
    SceneState authored{};
    for (int i = 0; i < kMaxLanes; ++i) {
        authored.sceneA.lanes[static_cast<size_t>(i)].noteSequenceLength = 4;
        authored.sceneA.lanes[static_cast<size_t>(i)].noteSequence[0].pitch = 99;
    }

    const auto blob = serializeSceneAsVersion(authored, kNoteSequenceStateVersion - 1);
    const SceneState loaded = deserializeScene(blob);

    for (int i = 0; i < kMaxLanes; ++i)
        EXPECT_EQ(loaded.sceneA.lanes[static_cast<size_t>(i)].noteSequenceLength, 0)
            << "lane " << i << ": a pre-v22 state must load single-pitched";
}

// groove-spec-v2 M003/S01 (GV15). A piece and its settings are saved after the scenes.
namespace {

// A preset as a project gives it back: reading puts the fields it does not use in order.
GrooveState presetAsRead(int index) {
    GrooveState groove = makeFactoryPreset(index);
    sanitizeGrooveState(groove);
    return groove;
}

// Every limit reached, and every passage and entry different.
std::unique_ptr<Piece> fullPiece() {
    auto piece = std::make_unique<Piece>();
    piece->passageCount = kMaxPassages;
    for (int p = 0; p < kMaxPassages; ++p)
        piece->passages[static_cast<size_t>(p)] = presetAsRead(p + 1);
    piece->entryCount = kMaxPieceEntries;
    for (int i = 0; i < kMaxPieceEntries; ++i) {
        piece->entries[static_cast<size_t>(i)] = {(i * 3) % kMaxPassages, piece->lengthPpq, 0.25 * (i + 1)};
        piece->lengthPpq += 0.25 * (i + 1);
    }
    return piece;
}

SceneState scenesWithSettings() {
    SceneState scene{};
    scene.sceneA = presetAsRead(2);
    scene.sceneB = presetAsRead(5);
    scene.piece = {true, {9, 3.5, true}};
    return scene;
}

std::vector<uint8_t> savedWith(const SceneState& scene, const Piece* piece, int32_t version = kCurrentStateVersion) {
    std::vector<uint8_t> bytes;
    EXPECT_TRUE(writeSceneState(
        [&bytes](const void* data, size_t size) {
            const auto* from = static_cast<const uint8_t*>(data);
            bytes.insert(bytes.end(), from, from + size);
            return true;
        },
        scene, version, piece));
    return bytes;
}

struct Opened {
    bool ok = false;
    SceneState scene{};
    std::unique_ptr<Piece> piece = std::make_unique<Piece>();

    explicit Opened(const std::vector<uint8_t>& bytes) {
        piece->passageCount = 7; // as if one had been there before
        size_t at = 0;
        ok = readSceneState(
            [&](void* data, size_t size) {
                if (at + size > bytes.size())
                    return false;
                std::memcpy(data, bytes.data() + at, size);
                at += size;
                return true;
            },
            scene, piece.get());
    }
};

// The bytes a state is saved as, less its piece and settings, to compare scenes by.
std::vector<uint8_t> scenesOf(const SceneState& scene) {
    return savedWith(scene, nullptr, kPieceStateVersion - 1);
}

std::vector<NoteEvent> notesOf(const Piece& piece) {
    std::vector<NoteEvent> notes;
    NoteEventBuffer block;
    TransportContext tc{};
    tc.playing = true;
    for (double at = 0.0; at < piece.lengthPpq; at += 0.5) {
        tc.ppqStart = at;
        tc.ppqEnd = at + 0.5;
        renderPiece(tc, piece, {}, block);
        notes.insert(notes.end(), block.events.begin(),
                     block.events.begin() + static_cast<std::ptrdiff_t>(block.count));
    }
    return notes;
}

} // namespace

TEST(StateMigration, APieceAtEveryLimitRoundTrips) {
    const auto piece = fullPiece();
    const auto scene = scenesWithSettings();
    const auto bytes = savedWith(scene, piece.get());
    const Opened opened(bytes);
    ASSERT_TRUE(opened.ok);
    EXPECT_EQ(savedWith(opened.scene, opened.piece.get()), bytes);
    EXPECT_TRUE(opened.scene.piece.chosen);
    EXPECT_EQ(opened.scene.piece.playback.startBar, 9);
    EXPECT_EQ(opened.scene.piece.playback.barPpq, 3.5);
    EXPECT_TRUE(opened.scene.piece.playback.repeat);
    ASSERT_EQ(opened.piece->entryCount, kMaxPieceEntries);
    EXPECT_EQ(opened.piece->lengthPpq, piece->lengthPpq);
    for (size_t i = 0; i < piece->entries.size(); ++i)
        EXPECT_EQ(opened.piece->entries[i].startPpq, piece->entries[i].startPpq) << i;
    const auto before = notesOf(*piece);
    const auto after = notesOf(*opened.piece);
    ASSERT_GT(before.size(), 1000u);
    ASSERT_EQ(after.size(), before.size());
    for (size_t i = 0; i < before.size(); ++i) {
        EXPECT_EQ(after[i].ppqPosition, before[i].ppqPosition);
        EXPECT_EQ(after[i].pitch, before[i].pitch);
        EXPECT_EQ(after[i].velocity, before[i].velocity);
    }
}

TEST(StateMigration, StateFromBeforePiecesOpensWithTheScenesChosen) {
    const auto authored = scenesWithSettings();
    for (int32_t version = 18; version < kPieceStateVersion; ++version) {
        SCOPED_TRACE(version);
        const Opened opened(savedWith(authored, nullptr, version));
        ASSERT_TRUE(opened.ok);
        EXPECT_EQ(opened.piece->passageCount, 0) << "a piece from the project before stayed";
        EXPECT_FALSE(opened.scene.piece.chosen);
        EXPECT_EQ(opened.scene.piece.playback.startBar, 1);
        EXPECT_FALSE(opened.scene.piece.playback.repeat);
        EXPECT_EQ(renderPatternToSMF(opened.scene, 8, 120.0), renderPatternToSMF(authored, 8, 120.0));
    }
}

TEST(StateMigration, AReaderThatAsksForNoPieceStillGetsTheScenes) {
    const auto piece = fullPiece();
    const auto scene = scenesWithSettings();
    const SceneState read = deserializeScene(savedWith(scene, piece.get()));
    EXPECT_EQ(scenesOf(read), scenesOf(scene));
    EXPECT_TRUE(read.piece.chosen);
}

// Damage in the piece costs the piece. The scenes, which come first, are kept.
TEST(StateMigration, ADamagedPieceIsDroppedAndTheScenesAreKept) {
    const auto scene = scenesWithSettings();
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const std::vector<std::pair<const char*, void (*)(Piece&, double)>> damage = {
        {"a passage that is not there", [](Piece& p, double) { p.entries[5].passage = kMaxPassages; }},
        {"a passage below 0", [](Piece& p, double) { p.entries[5].passage = -1; }},
        {"an entry of no length", [](Piece& p, double) { p.entries[5].lengthPpq = 0.0; }},
        {"a length below 0", [](Piece& p, double) { p.entries[5].lengthPpq = -4.0; }},
        {"a length that is not a number", [](Piece& p, double n) { p.entries[5].lengthPpq = n; }},
        {"a sounding entry too short", [](Piece& p, double) { p.entries[5].lengthPpq = 1e-9; }},
        {"a piece too long", [](Piece& p, double) { p.entries[5].lengthPpq = 4.0 * kMaxPieceWholeNotes; }},
    };
    for (const auto& [name, breakIt] : damage) {
        SCOPED_TRACE(name);
        const auto piece = fullPiece();
        breakIt(*piece, nan);
        const Opened opened(savedWith(scene, piece.get()));
        ASSERT_TRUE(opened.ok);
        EXPECT_EQ(opened.piece->passageCount, 0);
        EXPECT_EQ(opened.piece->entryCount, 0);
        EXPECT_EQ(scenesOf(opened.scene), scenesOf(scene));
    }

    const auto whole = savedWith(scene, fullPiece().get());
    const auto noPiece = savedWith(scene, nullptr);
    const size_t counts = noPiece.size() - sizeof(int32_t);
    for (const int32_t wrong : {-1, 0, kMaxPassages + 1, std::numeric_limits<int32_t>::max()}) {
        for (const size_t at : {counts, counts + sizeof(int32_t)}) {
            auto bytes = whole;
            const int32_t value = at == counts || wrong != kMaxPassages + 1 ? wrong : kMaxPieceEntries + 1;
            std::memcpy(bytes.data() + at, &value, sizeof(value));
            const Opened opened(bytes);
            ASSERT_TRUE(opened.ok) << wrong;
            EXPECT_EQ(opened.piece->passageCount, 0) << wrong;
        }
    }
    for (const size_t cut : {size_t{1}, size_t{700}, whole.size() - noPiece.size()}) {
        const Opened opened({whole.begin(), whole.end() - static_cast<std::ptrdiff_t>(cut)});
        ASSERT_TRUE(opened.ok) << cut;
        EXPECT_EQ(opened.piece->passageCount, 0) << cut;
        EXPECT_EQ(scenesOf(opened.scene), scenesOf(scene));
    }
}

TEST(StateMigration, SettingsOutOfRangeAreMadeSafe) {
    SceneState scene{};
    for (const double bar : {0.0, -4.0, 1e9, std::numeric_limits<double>::quiet_NaN()}) {
        scene.piece.playback = {-3, bar, false};
        const Opened opened(savedWith(scene, nullptr));
        ASSERT_TRUE(opened.ok);
        EXPECT_EQ(opened.scene.piece.playback.startBar, 1);
        EXPECT_EQ(opened.scene.piece.playback.barPpq, 4.0);
    }
    scene.piece.playback.startBar = std::numeric_limits<int>::max();
    EXPECT_EQ(Opened(savedWith(scene, nullptr)).scene.piece.playback.startBar, kMaxPieceStartBar);
}
