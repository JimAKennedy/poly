// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2024-2026 Jim Kennedy

// groove-spec-v2 M003/S01. The plug-in plays a piece beside its scenes. What it plays is
// compared with renderPiece(), which M002 proved against groove-spec's own cases.
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <random>
#include <string>
#include <thread>
#include <tuple>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include <gtest/gtest.h>

#include "controller_base.h"
#include "plugids.h"
#include "poly/groove_spec.h"
#include "poly/piece.h"
#include "poly/presets.h"
#include "poly/scene.h"
#include "poly/types.h"
#include "poly_test_host.h"

namespace {

using poly::Piece;
using poly::PiecePlayback;
using poly::PieceSettings;
using poly::SceneState;
using poly::test::MidiEvent;
using poly::test::PolyTestHost;

constexpr double kTempo = 120.0;

// Two passages, one of them in 7/8, and an entry that cuts its passage off.
const std::string kDocument = R"({"schemaVersion":2,
 "ensemble":{"lanes":{"kick":{"pulse":"1/16"},"hat":{"pulse":"1/8"}}},
 "passages":{
   "A":{"statements":[{"play":{"lane":"kick","pattern":{"euclid":[4,16]},"accent":{"residue":[16,[0]]}}},
                      {"play":{"lane":"hat","pattern":{"euclid":[8,8]}}}]},
   "B":{"statements":[{"play":{"lane":"kick","pattern":{"euclid":[5,14]}}}]}},
 "arrangement":[{"passage":"A","pulses":32,"of":"kick"},{"passage":"B","pulses":14,"of":"kick"},
                {"passage":"A","pulses":24,"of":"kick"}]})";

std::shared_ptr<const Piece> pieceFrom(const std::string& document) {
    auto result = poly::loadGroovePiece(document);
    if (const auto* loaded = std::get_if<poly::LoadedPiece>(&result))
        return loaded->piece;
    ADD_FAILURE() << std::get<std::vector<poly::SpecRefusal>>(result).front().reason;
    return std::make_shared<Piece>();
}

// One lane on this note, a hit on every sixteenth, for this many quarter notes.
std::shared_ptr<const Piece> drone(int note, double quarters) {
    auto piece = std::make_shared<Piece>();
    piece->passageCount = 1;
    auto& groove = piece->passages[0];
    groove.activeLaneCount = 1;
    groove.lanes[0].midiNote = static_cast<int16_t>(note);
    groove.lanes[0].timeline = true;
    groove.lanes[0].cycle = {1, 16};
    groove.lanes[0].fixedPatternLength = 1;
    groove.lanes[0].fixedPattern[0] = true;
    piece->entryCount = 1;
    piece->entries[0] = {0, 0.0, quarters};
    piece->lengthPpq = quarters;
    return piece;
}

using Note = std::tuple<double, int, float>; // song position, pitch, velocity

std::vector<Note> sorted(std::vector<Note> notes) {
    std::sort(notes.begin(), notes.end());
    return notes;
}

std::vector<Note> heard(const PolyTestHost& host) {
    std::vector<Note> notes;
    for (const auto& on : host.noteOnEvents())
        notes.emplace_back(on.ppqPosition, on.pitch, on.velocity);
    return sorted(notes);
}

// The whole of [from, to) at once, in half quarter notes.
std::vector<Note> wanted(const Piece& piece, const PiecePlayback& playback, double from, double to) {
    std::vector<Note> notes;
    poly::NoteEventBuffer block;
    poly::TransportContext tc{};
    tc.playing = true;
    tc.tempo = kTempo;
    for (double at = from; at < to; at += 0.5) {
        tc.ppqStart = at;
        tc.ppqEnd = std::min(to, at + 0.5);
        poly::renderPiece(tc, piece, playback, block);
        for (std::size_t i = 0; i < block.count; ++i)
            notes.emplace_back(block.events[i].ppqPosition, block.events[i].pitch, block.events[i].velocity);
    }
    return sorted(notes);
}

void expectSame(const std::vector<Note>& found, const std::vector<Note>& expected) {
    ASSERT_EQ(found.size(), expected.size());
    for (std::size_t i = 0; i < found.size(); ++i) {
        EXPECT_NEAR(std::get<0>(found[i]), std::get<0>(expected[i]), 1e-9) << i;
        EXPECT_EQ(std::get<1>(found[i]), std::get<1>(expected[i])) << i;
        EXPECT_FLOAT_EQ(std::get<2>(found[i]), std::get<2>(expected[i])) << i;
    }
}

struct Host {
    PolyTestHost plugin;
    double at = 0.0;

    Host() { EXPECT_TRUE(plugin.setup()); }
    void give(const std::shared_ptr<const Piece>& piece, const PieceSettings& settings) {
        plugin.injectPiece(piece.get(), sizeof(Piece), settings);
    }
    // Opens a project and lets it arrive, with the transport stopped.
    void open(const SceneState& scenes) {
        EXPECT_TRUE(plugin.loadState(PolyTestHost::stateBytes(scenes)));
        plugin.processBlock(0.0, kTempo, false);
    }
    void choose(bool piece) { plugin.injectParamChangeThroughProcess(poly::ParamIDs::kPlaysPiece, piece ? 1.0 : 0.0); }
    void play(int blocks) {
        for (int i = 0; i < blocks; ++i) {
            plugin.processBlock(at, kTempo, true);
            at += plugin.ppqPerBlock(kTempo);
        }
    }
    void playTo(double ppq) {
        while (at < ppq)
            play(1);
    }
};

// Each note-on has one note-off, no earlier, and nothing is left at the end.
void expectEveryNoteEnds(const std::vector<MidiEvent>& events) {
    std::map<std::pair<int, int>, int> sounding;
    for (const auto& event : events) {
        int& count = sounding[{event.channel, event.pitch}];
        count += event.type == MidiEvent::NoteOn ? 1 : -1;
        EXPECT_GE(count, 0) << "a note-off with no note, at " << event.ppqPosition;
    }
    for (const auto& [note, count] : sounding)
        EXPECT_EQ(count, 0) << "pitch " << note.second << " was left sounding";
}

} // namespace

// GV14
TEST(PieceInPlugin, PlaysWhatRenderPieceGivesAtAnyBlockSize) {
    const auto piece = pieceFrom(kDocument);
    std::mt19937 random(7);
    for (const PiecePlayback& playback : {PiecePlayback{}, PiecePlayback{3, 3.5, false}, PiecePlayback{2, 4.0, true}}) {
        for (int round = 0; round < 6; ++round) {
            const int size = std::uniform_int_distribution<int>(16, 4096)(random);
            SCOPED_TRACE(size);
            PolyTestHost plugin;
            ASSERT_TRUE(plugin.setup(44100.0, size));
            plugin.injectPiece(piece.get(), sizeof(Piece), {true, playback});
            const double start = round % 2 ? 5.3 : 0.0; // from the middle, too
            double at = start;
            for (; at < 48.0; at += plugin.ppqPerBlock(kTempo))
                plugin.processBlock(at, kTempo, true);
            const auto expected = wanted(*piece, playback, start, at);
            ASSERT_GT(expected.size(), 20u);
            expectSame(heard(plugin), expected);
        }
    }
}

TEST(PieceInPlugin, TheParameterChoosesTheScenesOrThePiece) {
    const auto piece = drone(90, 400.0);
    Host never;
    never.play(300);
    const auto scenes = heard(never.plugin);
    ASSERT_GT(scenes.size(), 20u);

    Host host;
    host.give(piece, {});
    host.play(100);
    host.choose(true);
    host.play(100);
    host.choose(false);
    host.play(100);
    const double block = host.plugin.ppqPerBlock(kTempo);
    std::vector<Note> expected;
    for (const auto& note : scenes)
        if (std::get<0>(note) < 100 * block || std::get<0>(note) >= 200 * block)
            expected.push_back(note);
    const auto middle = wanted(*piece, {}, 100 * block, 200 * block);
    expected.insert(expected.end(), middle.begin(), middle.end());
    expectSame(heard(host.plugin), sorted(expected));
}

TEST(PieceInPlugin, WithNoPieceTheScenesPlay) {
    Host plain;
    plain.play(200);
    Host asked;
    asked.choose(true);
    asked.play(200);
    ASSERT_FALSE(heard(plain.plugin).empty());
    expectSame(heard(asked.plugin), heard(plain.plugin));

    // And when the piece is taken away while it plays.
    Host taken;
    taken.give(drone(90, 400.0), {true, {}});
    taken.play(100);
    taken.plugin.injectPiece(nullptr, 0, {true, {}});
    taken.plugin.clearEvents();
    taken.play(100);
    for (const auto& note : heard(taken.plugin))
        EXPECT_NE(std::get<1>(note), 90);
    EXPECT_FALSE(heard(taken.plugin).empty());
}

// Saved automation of the scene selector holds 0, 0.5 and 1. A piece must not change what
// they mean, whether it is loaded or has just been played.
TEST(PieceInPlugin, SavedAutomationOfTheSceneSelectorMeansWhatItDid) {
    SceneState scenes{};
    scenes.sceneA = poly::makeFactoryPreset(3);
    scenes.sceneB = poly::makeFactoryPreset(9);
    scenes.morphAmount = 0.5f;
    std::vector<std::vector<Note>> each;
    for (const double value : {0.0, 0.5, 1.0}) {
        for (const auto select : {poly::SceneSelect::A, poly::SceneSelect::B, poly::SceneSelect::Morph}) {
            if (static_cast<double>(select) != value * 2.0)
                continue;
            SceneState chosen = scenes;
            chosen.select = select;
            Host saved;
            saved.open(chosen);
            saved.play(200);
            each.push_back(heard(saved.plugin));
        }
        for (const bool pieceFirst : {false, true}) {
            SCOPED_TRACE(value);
            Host automated;
            automated.open(scenes);
            if (pieceFirst) {
                automated.give(drone(90, 400.0), {true, {}});
                automated.play(1);
                automated.at = 0.0;
                automated.choose(false);
            }
            automated.plugin.injectParamChangeThroughProcess(poly::ParamIDs::kSceneSelect, value);
            automated.plugin.clearEvents();
            automated.play(200);
            expectSame(heard(automated.plugin), each.back());
        }
    }
    EXPECT_NE(each[0], each[1]);
    EXPECT_NE(each[1], each[2]);
    EXPECT_NE(each[0], each[2]);
}

// GV19
TEST(PieceInPlugin, EveryNoteEnds) {
    const auto piece = pieceFrom(kDocument);
    { // across its entries and past its end
        Host host;
        host.give(piece, {true, {}});
        host.playTo(24.0);
        ASSERT_GT(host.plugin.noteOnEvents().size(), 20u);
        expectEveryNoteEnds(host.plugin.events());
    }
    for (const bool toPiece : {false, true}) { // when the choice changes, at any moment
        for (int blocks = 20; blocks < 60; ++blocks) {
            Host host;
            host.give(piece, {!toPiece, {1, 4.0, true}});
            host.play(blocks);
            host.choose(toPiece);
            host.play(40);
            host.plugin.stopAndFlush(host.at, kTempo);
            expectEveryNoteEnds(host.plugin.events());
        }
    }
    for (int blocks = 1; blocks < 60; ++blocks) { // at a stop, and after a jump
        Host host;
        host.give(piece, {true, {}});
        host.play(blocks);
        host.at = 9.7;
        host.play(blocks);
        host.plugin.stopAndFlush(host.at, kTempo);
        expectEveryNoteEnds(host.plugin.events());
    }
}

TEST(PieceInPlugin, MacrosAndTheChainDoNotTouchAPiece) {
    const auto piece = pieceFrom(kDocument);
    SceneState scenes{};
    scenes.sceneA.macros = {1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f};
    scenes.chain.enabled = true;
    scenes.chain.entryCount = 2;
    Host host;
    ASSERT_TRUE(host.plugin.loadState(host.plugin.stateBytes(scenes)));
    host.give(piece, {true, {}});
    host.plugin.injectParamChangeThroughProcess(poly::ParamIDs::kFillManualTrigger, 1.0);
    host.playTo(20.0);
    expectSame(heard(host.plugin), wanted(*piece, {}, 0.0, host.at));
}

// GV15, the plug-in's half of it.
TEST(PieceInPlugin, AProjectKeepsThePieceAndItsSettings) {
    const auto piece = pieceFrom(kDocument);
    const PieceSettings settings{true, {3, 3.5, true}};
    Host first;
    first.open(SceneState{});
    first.give(piece, settings);
    first.playTo(20.0);
    const auto project = first.plugin.saveState();
    ASSERT_FALSE(project.empty());

    Host second;
    second.give(drone(90, 400.0), {true, {}}); // the project before had another
    second.play(5);
    ASSERT_TRUE(second.plugin.loadState(project));
    second.plugin.clearEvents();
    second.at = 0.0;
    second.playTo(20.0);
    expectSame(heard(second.plugin), wanted(*piece, settings.playback, 0.0, second.at));
    EXPECT_EQ(second.plugin.saveState(), project);

    // A project without one takes it away.
    ASSERT_TRUE(second.plugin.loadState(second.plugin.stateBytes(SceneState{})));
    second.play(1);
    PolyTestHost untouched;
    ASSERT_TRUE(untouched.setup());
    ASSERT_TRUE(untouched.loadState(untouched.stateBytes(SceneState{})));
    untouched.processBlock(0.0, kTempo, true);
    EXPECT_EQ(second.plugin.saveState(), untouched.saveState());
}

TEST(PieceInPlugin, TheLastOneSentWins) {
    const PieceSettings on{true, {}};
    SceneState project{};
    project.piece.playback.startBar = 5;
    {
        Host host; // a project after a piece and its settings
        host.give(drone(90, 400.0), on);
        host.plugin.injectPieceSettings({true, {7, 4.0, false}});
        ASSERT_TRUE(host.plugin.loadState(host.plugin.stateBytes(project)));
        host.play(1);
        host.play(50);
        for (const auto& note : heard(host.plugin))
            EXPECT_NE(std::get<1>(note), 90);
        EXPECT_EQ(host.plugin.savedScenes().piece.playback.startBar, 5);
    }
    {
        Host host; // a piece after a project, and settings after that
        ASSERT_TRUE(host.plugin.loadState(host.plugin.stateBytes(project)));
        host.give(drone(80, 400.0), on);
        host.give(drone(90, 400.0), on);
        host.plugin.injectPieceSettings({true, {2, 4.0, false}});
        host.playTo(12.0);
        expectSame(heard(host.plugin), wanted(*drone(90, 400.0), {2, 4.0, false}, 0.0, host.at));
        EXPECT_EQ(host.plugin.handshakeDrops().piece, 2u) << "the project's empty one, and the first drone";
        EXPECT_EQ(host.plugin.handshakeApplied().piece, 1u);
    }
}

TEST(PieceInPlugin, AWrongMessageChangesNothing) {
    const auto piece = drone(90, 400.0);
    const std::vector<uint8_t> large(sizeof(Piece) + 1);
    Host host;
    host.plugin.injectPiece(piece.get(), sizeof(Piece) - 1, {true, {}});
    host.plugin.injectPiece(large.data(), large.size(), {true, {}});
    host.play(50);
    EXPECT_EQ(host.plugin.handshakeApplied().piece, 0u);
    EXPECT_FALSE(host.plugin.savedScenes().piece.chosen);
}

// GV18. A new piece arrives as often as it can while blocks play. Each is a drone on its own
// note, so a block that held parts of two would sound both or neither.
TEST(PieceInPlugin, APieceIsReplacedWhole) {
    constexpr int kRounds = 2000;
    std::vector<std::shared_ptr<const Piece>> pieces;
    for (int note = 40; note < 56; ++note) {
        auto piece = std::make_shared<Piece>(*drone(note, 400.0));
        for (auto& passage : piece->passages) // all of it differs, to its last byte
            for (auto& lane : passage.lanes)
                lane.midiNote = static_cast<int16_t>(note);
        piece->passageCount = poly::kMaxPassages;
        piece->entryCount = poly::kMaxPieceEntries;
        for (int i = 0; i < poly::kMaxPieceEntries; ++i)
            piece->entries[static_cast<std::size_t>(i)] = {i % poly::kMaxPassages, i * 0.25, 0.25};
        piece->lengthPpq = poly::kMaxPieceEntries * 0.25;
        for (auto& passage : piece->passages)
            passage = piece->passages[0];
        pieces.push_back(piece);
    }
    Host host;
    host.give(pieces[0], {true, {1, 4.0, true}});
    host.play(1);
    std::atomic<bool> done{false};
    std::thread editor([&] {
        for (int round = 0; round < kRounds; ++round) {
            host.plugin.injectPiece(pieces[static_cast<std::size_t>(round) % pieces.size()].get(), sizeof(Piece),
                                    {true, {1, 4.0, true}});
            if (round % 3 == 0)
                std::this_thread::yield();
        }
        done.store(true);
    });
    int mixed = 0;
    int silent = 0;
    // A block of 512 samples is shorter than a sixteenth note here, so each block begins on one.
    for (int block = 0; !done.load() || block < 100; ++block) {
        host.plugin.clearEvents();
        host.plugin.processBlock(0.25 * (block % 64), kTempo, true);
        const auto notes = host.plugin.noteOnEvents();
        silent += notes.empty() ? 1 : 0;
        for (const auto& note : notes)
            mixed += note.pitch != notes.front().pitch ? 1 : 0;
    }
    editor.join();
    host.plugin.processBlock(0.0, kTempo, true);
    EXPECT_EQ(mixed, 0);
    EXPECT_EQ(silent, 0);
    EXPECT_EQ(host.plugin.handshakeApplied().piece + host.plugin.handshakeDrops().piece, kRounds + 1u);
}

// The scenes are copied in every block, for saving and for the page. A piece is about
// 150 KB, and this fails if one is ever put among them.
TEST(PieceInPlugin, ThePieceIsNoPartOfWhatEveryBlockCopies) {
    static_assert(sizeof(SceneState) < 40000);
    static_assert(sizeof(Piece) > 3 * sizeof(SceneState));
    SUCCEED();
}
