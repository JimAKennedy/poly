// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2024-2026 Jim Kennedy

// groove-spec M003/S01. A whole scene reaches the audio thread in one message, and no
// block plays part of it. What plays afterwards is compared with a plug-in that only
// ever had the new groove.
#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>
#include <thread>
#include <tuple>
#include <variant>
#include <vector>

#include <gtest/gtest.h>

#include "controller_base.h"
#include "poly/groove_spec.h"
#include "poly/presets.h"
#include "poly/scene.h"
#include "poly/state_io.h"
#include "poly/types.h"
#include "poly_test_host.h"

namespace {

using poly::GrooveState;
using poly::SceneState;
using poly::test::PolyTestHost;

constexpr double kTempo = 120.0;
constexpr int kRounds = 3000;

std::vector<uint8_t> bytesOf(const SceneState& scenes) {
    std::vector<uint8_t> bytes;
    EXPECT_TRUE(poly::writeSceneState(
        [&bytes](const void* data, std::size_t size) {
            const auto* from = static_cast<const uint8_t*>(data);
            bytes.insert(bytes.end(), from, from + size);
            return true;
        },
        scenes));
    return bytes;
}

SceneState readBack(const std::vector<uint8_t>& bytes) {
    SceneState scenes{};
    std::size_t at = 0;
    EXPECT_TRUE(poly::readSceneState(
        [&bytes, &at](void* data, std::size_t size) {
            if (at + size > bytes.size())
                return false;
            std::copy_n(bytes.data() + at, size, static_cast<uint8_t*>(data));
            at += size;
            return true;
        },
        scenes));
    return scenes;
}

// A groove as a project keeps it, so two can be compared whole. Reading puts some unused
// fields in order, so both sides have been read once.
std::vector<uint8_t> kept(const GrooveState& groove) {
    SceneState scenes{};
    scenes.sceneA = groove;
    return bytesOf(readBack(bytesOf(scenes)));
}

// What the plug-in would save now. It can be asked once after each block.
SceneState savedBy(PolyTestHost& host) {
    return readBack(host.saveState());
}

// The macros at their ends, where gliding away from them would be heard at once.
GrooveState oldGroove() {
    GrooveState groove = poly::makeFactoryPreset(0);
    groove.macros = {1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f};
    return groove;
}

// Every lane sounds, and the macros can be heard on all of them.
GrooveState newGroove() {
    GrooveState groove{};
    groove.activeLaneCount = poly::kMaxLanes;
    for (int i = 0; i < poly::kMaxLanes; ++i) {
        auto& lane = groove.lanes[static_cast<std::size_t>(i)];
        lane.id = i;
        lane.midiNote = static_cast<int16_t>(80 + i);
        lane.cycle = {8 + i, 16};
        lane.hitCount = 3 + i / 2;
    }
    groove.macros = {0.0f, 0.5f, 0.0f, 0.0f, 0.0f, 0.0f};
    return groove;
}

using Note = std::tuple<int, int, int, float, int>; // block, sample, pitch, velocity, channel

struct Player {
    PolyTestHost host;
    int block = 0;

    explicit Player(const SceneState& scenes) {
        EXPECT_TRUE(host.setup());
        EXPECT_TRUE(host.loadState(bytesOf(scenes)));
    }
    std::vector<Note> play(int blocks) {
        std::vector<Note> notes;
        for (int i = 0; i < blocks; ++i, ++block) {
            host.clearEvents();
            host.processBlock(block * host.ppqPerBlock(kTempo), kTempo, true);
            for (const auto& on : host.noteOnEvents())
                notes.emplace_back(block, on.sampleOffset, on.pitch, on.velocity, on.channel);
        }
        return notes;
    }
    // As the editor replaces a groove.
    void send(int scene, const GrooveState& groove) {
        auto& cached = host.controller().mutableCachedState();
        (scene == 1 ? cached.sceneB : cached.sceneA) = groove;
        host.controller().sendScene(scene);
    }
};

SceneState only(const GrooveState& groove) {
    SceneState scenes{};
    scenes.sceneA = groove;
    scenes.sceneB = groove;
    return scenes;
}

} // namespace

TEST(SceneUpdate, NoBlockPlaysPartOfTheOldGroove) {
    // 23 blocks end in the middle of a beat, and 700 last about four bars more.
    Player changed(only(oldGroove()));
    changed.play(23);
    changed.send(0, newGroove());
    const auto heard = changed.play(700);

    Player always(only(newGroove()));
    always.play(23);
    const auto wanted = always.play(700);
    ASSERT_GT(wanted.size(), 30u);
    EXPECT_EQ(heard, wanted);

    Player never(only(oldGroove()));
    never.play(23);
    EXPECT_NE(never.play(700), wanted) << "the two grooves sound alike, so this proves nothing";
}

TEST(SceneUpdate, ReachesItsOwnSceneWhileAChainPlaysTheOther) {
    SceneState chained = only(oldGroove());
    chained.chain.enabled = true;
    chained.chain.entryCount = 2;
    chained.chain.entries[0] = {poly::SceneSelect::A, 1};
    chained.chain.entries[1] = {poly::SceneSelect::B, 1};
    SceneState after = chained;
    after.sceneB = newGroove();

    Player changed(chained);
    changed.play(23); // still in the first bar, which plays A
    changed.send(1, newGroove());
    const auto heard = changed.play(700);
    Player always(after);
    always.play(23);
    EXPECT_EQ(heard, always.play(700));
    {
        const auto saved = savedBy(changed.host);
        EXPECT_EQ(kept(saved.sceneA), kept(oldGroove()));
        EXPECT_EQ(kept(saved.sceneB), kept(newGroove()));
    }
}

TEST(SceneUpdate, BothScenesArriveWithNoBlockBetween) {
    GrooveState second = newGroove();
    second.lanes[3].hitCount = 1;
    Player player(only(oldGroove()));
    player.send(0, newGroove());
    player.send(1, second);
    player.play(1);
    {
        const auto saved = savedBy(player.host);
        EXPECT_EQ(kept(saved.sceneA), kept(newGroove()));
        EXPECT_EQ(kept(saved.sceneB), kept(second));
    }
    EXPECT_EQ(player.host.handshakeDrops().scene, 0u);
    EXPECT_EQ(player.host.handshakeApplied().scene, 2u);

    // Two for one scene: the later one wins, and the other is counted.
    player.send(0, second);
    player.send(0, newGroove());
    player.play(1);
    {
        const auto saved = savedBy(player.host);
        EXPECT_EQ(kept(saved.sceneA), kept(newGroove()));
    }
    EXPECT_EQ(player.host.handshakeDrops().scene, 1u);
    EXPECT_EQ(player.host.handshakeApplied().scene, 3u);
}

TEST(SceneUpdate, AProjectOpenedAfterwardsWins) {
    const SceneState project = only(poly::makeFactoryPreset(5));
    Player player(only(oldGroove()));
    player.send(0, newGroove());
    ASSERT_TRUE(player.host.loadState(bytesOf(project)));
    player.play(2);
    {
        const auto saved = savedBy(player.host);
        EXPECT_EQ(kept(saved.sceneA), kept(project.sceneA));
    }

    // And one opened before it is the project it changes.
    ASSERT_TRUE(player.host.loadState(bytesOf(only(oldGroove()))));
    player.send(0, newGroove());
    player.play(2);
    {
        const auto saved = savedBy(player.host);
        EXPECT_EQ(kept(saved.sceneA), kept(newGroove()));
        EXPECT_EQ(kept(saved.sceneB), kept(oldGroove()));
    }
}

TEST(SceneUpdate, KeepsTheOrderOfSingleEdits) {
    std::array<int, poly::kMaxSteps> cells{};
    std::array<bool, poly::kMaxSteps> pattern{};
    std::array<float, poly::kMaxSteps> values{};
    cells.fill(3);
    pattern.fill(true);
    values.fill(0.25f);
    poly::Envelope envelope{};
    envelope.depth = 0.75f;
    const auto editEveryKind = [&](PolyTestHost& host) {
        host.injectCellSizes(1, cells);
        host.injectTimelinePattern(2, pattern, 11);
        host.injectMicroTiming(3, values);
        host.injectEnvelope(4, 0, true, envelope);
        host.injectAccentMask(5, values);
    };
    GrooveState edited = newGroove();
    edited.lanes[1].cellSizes = cells;
    edited.lanes[2].fixedPattern = pattern;
    edited.lanes[2].fixedPatternLength = 11;
    edited.lanes[3].microTimingMs = values;
    edited.lanes[4].envelopes[0].envelope = envelope;
    edited.lanes[4].envelopes[0].active = true;
    edited.lanes[4].envelopeCount = 1;
    edited.lanes[5].accents.steps = values;

    Player before(only(oldGroove()));
    editEveryKind(before.host); // of the groove about to go
    before.send(0, newGroove());
    before.play(2);
    {
        const auto saved = savedBy(before.host);
        EXPECT_EQ(kept(saved.sceneA), kept(newGroove()));
    }

    Player after(only(oldGroove()));
    after.send(0, newGroove());
    editEveryKind(after.host);
    after.play(2);
    {
        const auto saved = savedBy(after.host);
        EXPECT_EQ(kept(saved.sceneA), kept(edited));
    }
}

TEST(SceneUpdate, AWrongMessageChangesNothing) {
    const GrooveState groove = newGroove();
    const std::vector<uint8_t> large(sizeof(groove) + 1);
    Player player(only(oldGroove()));
    player.host.injectScene(0, &groove, sizeof(groove) - 1);
    player.host.injectScene(0, large.data(), large.size());
    player.host.injectScene(2, &groove, sizeof(groove));
    player.host.injectScene(-1, &groove, sizeof(groove));
    player.play(1);
    EXPECT_EQ(kept(savedBy(player.host).sceneA), kept(oldGroove()));
    EXPECT_EQ(player.host.handshakeApplied().scene, 0u);
}

// As the editor does it when a person chooses one.
TEST(SceneUpdate, EveryPresetArrivesWhole) {
    for (int index = 0; index < poly::kFactoryPresetCount; ++index) {
        SCOPED_TRACE(poly::getFactoryPresetInfo(index).name);
        const GrooveState preset = poly::makeFactoryPreset(index);
        Player player(only(newGroove()));
        player.host.controller().replaceActiveScene(preset);
        player.play(1);
        const auto saved = savedBy(player.host);
        EXPECT_TRUE(kept(saved.sceneA) == kept(preset));
        EXPECT_TRUE(kept(saved.sceneB) == kept(newGroove()));
    }
}

TEST(SceneUpdate, APresetGoesToTheSelectedScene) {
    SceneState scenes = only(newGroove());
    scenes.select = poly::SceneSelect::B;
    Player player(scenes);
    player.host.controller().replaceActiveScene(poly::makeFactoryPreset(0));
    player.play(1);
    const auto saved = savedBy(player.host);
    EXPECT_TRUE(kept(saved.sceneA) == kept(newGroove()));
    EXPECT_TRUE(kept(saved.sceneB) == kept(poly::makeFactoryPreset(0)));
}

// The order holds while blocks are being played, too. Each round opens a project, sends a
// scene and makes one edit, as fast as it can.
TEST(SceneUpdate, KeepsTheOrderWhileBlocksPlay) {
    const auto project = bytesOf(only(oldGroove()));
    std::array<float, poly::kMaxSteps> accents{};
    GrooveState groove = newGroove();
    PolyTestHost host;
    ASSERT_TRUE(host.setup());
    std::atomic<int> started{0};
    std::atomic<int> finished{0};
    std::thread editor([&] {
        for (int round = 1; round <= kRounds; ++round) {
            while (finished.load() != round - 1)
                std::this_thread::yield();
            started.store(round);
            accents[0] = static_cast<float>(round) / kRounds; // saving keeps 0 to 1
            groove.seed = static_cast<uint32_t>(round);
            host.loadState(project);
            host.controller().mutableCachedState().sceneA = groove;
            host.controller().sendScene(0);
            host.injectAccentMask(5, accents);
            started.store(-round);
        }
    });
    int wrong = 0;
    for (int round = 1; round <= kRounds; ++round) {
        while (started.load() != round && started.load() != -round)
            std::this_thread::yield();
        while (started.load() != -round)
            host.processBlock(0.0, kTempo, false);
        host.processBlock(0.0, kTempo, false);
        const auto saved = savedBy(host).sceneA;
        if (saved.seed != static_cast<uint32_t>(round) || saved.lanes[7].midiNote != 87 ||
            saved.lanes[5].accents.steps[0] != static_cast<float>(round) / kRounds)
            ++wrong;
        finished.store(round);
    }
    editor.join();
    EXPECT_EQ(wrong, 0) << "of " << kRounds;
}
