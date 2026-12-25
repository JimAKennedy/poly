// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2024-2026 Jim Kennedy

// groove-spec-v2 M003/S01. The plug-in plays a piece beside its scenes. What it plays is
// compared with renderPiece(), which M002 proved against groove-spec's own cases.
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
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
#include <nlohmann/json.hpp>

#include "controller_base.h"
#include "host_ear.h"
#include "plugids.h"
#include "poly/groove_spec.h"
#include "poly/offline_render.h"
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
using poly::test::HostEar;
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

// A plug-in saves once for each block it has played.
std::vector<uint8_t> projectOf(Host& host) {
    host.plugin.processBlock(host.at, kTempo, false);
    return host.plugin.saveFullPluginState();
}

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

// GV18. A new piece arrives as often as it can while blocks play. All of a piece is on one
// note, and a block reads all eight of its passages, so a block that held parts of two
// would sound both.
TEST(PieceInPlugin, APieceIsReplacedWhole) {
    constexpr int kRounds = 4000;
    const PieceSettings on{true, {1, 4.0, true}};
    std::vector<std::shared_ptr<const Piece>> pieces;
    for (int note = 40; note < 56; ++note) {
        auto piece = std::make_shared<Piece>(*drone(note, 0.25));
        piece->passages.fill(piece->passages[0]);
        piece->passageCount = poly::kMaxPassages;
        piece->entryCount = poly::kMaxPieceEntries;
        for (int i = 0; i < poly::kMaxPieceEntries; ++i)
            piece->entries[static_cast<std::size_t>(i)] = {i % poly::kMaxPassages, i * 0.25, 0.25};
        piece->lengthPpq = poly::kMaxPieceEntries * 0.25;
        pieces.push_back(piece);
    }
    PolyTestHost plugin;
    ASSERT_TRUE(plugin.setup(44100.0, 44100)); // a second, which is two quarter notes
    plugin.injectPiece(pieces[0].get(), sizeof(Piece), on);
    plugin.processBlock(0.0, kTempo, true);
    std::atomic<bool> done{false};
    std::thread editor([&] {
        for (int round = 0; round < kRounds; ++round)
            plugin.injectPiece(pieces[static_cast<std::size_t>(round) % pieces.size()].get(), sizeof(Piece), on);
        done.store(true);
    });
    int mixed = 0;
    int wrong = 0;
    for (int block = 0; !done.load() || block < 100; ++block) {
        plugin.clearEvents();
        plugin.processBlock(2.0 * block, kTempo, true);
        const auto notes = plugin.noteOnEvents();
        wrong += notes.size() == 8 ? 0 : 1;
        for (const auto& note : notes)
            mixed += note.pitch != notes.front().pitch ? 1 : 0;
    }
    editor.join();
    plugin.processBlock(0.0, kTempo, true);
    EXPECT_EQ(mixed, 0);
    EXPECT_EQ(wrong, 0);
    EXPECT_EQ(plugin.handshakeApplied().piece + plugin.handshakeDrops().piece, kRounds + 1u);
}

// The scenes are copied in every block, for saving and for the page. A piece is about
// 150 KB, and this fails if one is ever put among them.
TEST(PieceInPlugin, ThePieceIsNoPartOfWhatEveryBlockCopies) {
    static_assert(sizeof(SceneState) < 40000);
    static_assert(sizeof(Piece) > 3 * sizeof(SceneState));
    SUCCEED();
}

// GV16 and GV17, through the controller a person's file goes through.
namespace {

// One lane, its hits this many sixteenths apart.
std::string grooveOf(int apart) {
    return R"({"schemaVersion":1,"ensemble":{"lanes":{"snare":{"pulse":"1/16"}}},"statements":[
        {"play":{"lane":"snare","pattern":{"residue":[)" +
           std::to_string(apart) + ",[0]]}}}]}";
}

std::string pieceOf(int apart) {
    return R"({"schemaVersion":2,"ensemble":{"lanes":{"hat":{"pulse":"1/16"},"kick":{"pulse":"1/16"}}},
        "passages":{"Verse":{"meter":{"groups":[2,2,3],"pulse":"1/8"},"statements":[
            {"play":{"lane":"kick","pattern":{"residue":[)" +
           std::to_string(apart) + R"(,[0]]}}}]}},"arrangement":[{"passage":"Verse","pulses":112,"of":"kick"}]})";
}

// What the plug-in plays from the start, and all a person sees of a load.
struct Seen {
    std::vector<Note> notes;
    bool chosen = false;
    std::string scenes;
    std::string piece;
    bool operator==(const Seen&) const = default;
};

Seen seenIn(Host& host) {
    auto& controller = host.plugin.controller();
    Seen seen;
    host.plugin.clearEvents();
    host.at = 0.0;
    host.playTo(8.0);
    seen.notes = heard(host.plugin);
    seen.chosen = controller.getParamNormalized(poly::ParamIDs::kPlaysPiece) > 0.5;
    EXPECT_EQ(host.plugin.savedScenes().piece.chosen, seen.chosen);
    seen.scenes = controller.presetLabel();
    for (int lane = 0; lane < poly::kMaxLanes; ++lane)
        seen.scenes += "/" + controller.laneName(lane);
    seen.piece = controller.pieceLabel();
    for (const auto& name : controller.heldPiece().laneNames)
        seen.piece += "/" + name;
    for (const auto& name : controller.heldPiece().passageNames)
        seen.piece += "/" + name;
    return seen;
}

} // namespace

TEST(PieceInController, EveryPairLoadsAndGoesBack) {
    for (const bool firstIsPiece : {false, true}) {
        for (const bool secondIsPiece : {false, true}) {
            SCOPED_TRACE(std::string(firstIsPiece ? "piece" : "groove") + (secondIsPiece ? ", piece" : ", groove"));
            Host host;
            auto& controller = host.plugin.controller();
            ASSERT_TRUE(controller.loadSpec(firstIsPiece ? pieceOf(3) : grooveOf(3), "first.json").ok);
            const auto first = seenIn(host);
            EXPECT_EQ(first.chosen, firstIsPiece);
            ASSERT_GT(first.notes.size(), 5u);

            const auto result = controller.loadSpec(secondIsPiece ? pieceOf(5) : grooveOf(5), "second.json");
            ASSERT_TRUE(result.ok);
            EXPECT_EQ(result.isPiece, secondIsPiece);
            const auto second = seenIn(host);
            EXPECT_EQ(second.chosen, secondIsPiece);
            EXPECT_NE(second.notes, first.notes);
            if (secondIsPiece) {
                EXPECT_EQ(second.scenes, first.scenes) << "a piece has names of its own";
                EXPECT_EQ(second.piece, "second/hat/kick///////Verse");
            } else {
                EXPECT_EQ(second.piece, first.piece) << "the piece is still there to go back to";
            }

            const auto back = controller.undoSpec();
            ASSERT_TRUE(back.ok);
            EXPECT_EQ(back.isPiece, secondIsPiece);
            EXPECT_EQ(seenIn(host), first);
            EXPECT_FALSE(controller.undoSpec().ok);
        }
    }
}

// Automation reaches the audio thread, and the parameter here. It is what a load replaces.
TEST(PieceInController, GoingBackRestoresAChoiceMadeByAutomation) {
    Host host;
    auto& controller = host.plugin.controller();
    ASSERT_TRUE(controller.loadSpec(pieceOf(3), "a.json").ok);
    host.play(1); // the piece has arrived
    controller.setParamNormalized(poly::ParamIDs::kPlaysPiece, 0.0);
    host.choose(false);
    const auto before = seenIn(host);
    EXPECT_FALSE(before.chosen);
    ASSERT_TRUE(controller.loadSpec(pieceOf(5), "b.json").ok);
    EXPECT_TRUE(seenIn(host).chosen);
    ASSERT_TRUE(controller.undoSpec().ok);
    EXPECT_EQ(seenIn(host), before);
}

TEST(PieceInController, AnotherPieceKeepsStartAndRepeat) {
    Host host;
    auto& controller = host.plugin.controller();
    ASSERT_TRUE(controller.loadSpec(pieceOf(3), "a.json").ok);
    controller.mutableCachedState().piece.playback = {2, 4.0, true};
    controller.sendPieceSettings();
    ASSERT_TRUE(controller.loadSpec(pieceOf(5), "b.json").ok);
    host.playTo(40.0);
    expectSame(heard(host.plugin), wanted(*pieceFrom(pieceOf(5)), {2, 4.0, true}, 0.0, host.at));
}

TEST(PieceInController, ARefusedDocumentChangesNothing) {
    Host host;
    auto& controller = host.plugin.controller();
    ASSERT_TRUE(controller.loadSpec(pieceOf(3), "a.json").ok);
    const auto before = seenIn(host);
    std::string wrong = pieceOf(3);
    wrong.replace(wrong.find("\"passage\":\"Verse\""), 17, "\"passage\":\"Other\"");
    EXPECT_FALSE(controller.loadSpec(wrong, "wrong.json").ok);
    EXPECT_FALSE(controller.loadSpec("{", "cut.json").ok);
    EXPECT_EQ(seenIn(host), before);
}

TEST(PieceInController, TheHostSeesTheChoiceAndRecordsNoEdits) {
    HostEar ear;
    Host host;
    auto& controller = host.plugin.controller();
    controller.setComponentHandler(&ear);
    ASSERT_TRUE(controller.loadSpec(pieceOf(3), "a.json").ok);
    EXPECT_EQ(ear.valuesChanged, 1);
    ASSERT_TRUE(controller.loadSpec(grooveOf(3), "b.json").ok);
    EXPECT_EQ(ear.valuesChanged, 2);
    ASSERT_TRUE(controller.undoSpec().ok);
    EXPECT_EQ(ear.valuesChanged, 3);
    EXPECT_EQ(ear.dirty, 3);
    EXPECT_EQ(ear.edits, 0) << "an edit would be recorded as automation";
    controller.setComponentHandler(nullptr);
}

TEST(PieceInController, TheProjectKeepsAllOfIt) {
    Host first;
    first.open(SceneState{});
    auto& saved = first.plugin.controller();
    ASSERT_TRUE(saved.loadSpec(grooveOf(3), "groove.json").ok);
    ASSERT_TRUE(saved.loadSpec(pieceOf(3), "piece.json").ok);
    saved.mutableCachedState().piece.playback = {2, 3.5, true};
    saved.sendPieceSettings();
    const auto before = seenIn(first);
    ASSERT_GT(before.notes.size(), 3u);
    const auto project = projectOf(first);

    Host second;
    ASSERT_TRUE(second.plugin.controller().loadSpec(pieceOf(5), "gone.json").ok);
    ASSERT_TRUE(second.plugin.loadFullPluginState(project));
    EXPECT_EQ(seenIn(second), before);
    const auto& opened = second.plugin.controller();
    EXPECT_EQ(opened.heldPiece().passageBarPpq, std::vector<double>{3.5});
    EXPECT_EQ(opened.cachedState().piece.playback.startBar, 2);
    EXPECT_EQ(opened.cachedState().piece.playback.barPpq, 3.5);
    EXPECT_TRUE(opened.cachedState().piece.playback.repeat);
    EXPECT_FALSE(second.plugin.controller().undoSpec().ok) << "that belongs to the project before";
    EXPECT_EQ(projectOf(second), project);
}

// The names of the piece are the last thing in the controller's state.
TEST(PieceInController, WithoutItsNamesAPieceHasNumbersForNames) {
    Host first;
    ASSERT_TRUE(first.plugin.controller().loadSpec(pieceOf(3), "piece.json").ok);
    const auto before = seenIn(first);
    const auto whole = projectOf(first);
    for (const std::size_t cut : {1u, 9u, 20u}) {
        SCOPED_TRACE(cut);
        auto project = whole;
        project.resize(project.size() - cut);
        uint32_t processorBytes = 0;
        std::memcpy(&processorBytes, project.data(), sizeof(processorBytes));
        const std::size_t at = sizeof(uint32_t) + processorBytes;
        const auto controllerBytes = static_cast<uint32_t>(project.size() - at - sizeof(uint32_t));
        std::memcpy(project.data() + at, &controllerBytes, sizeof(controllerBytes));
        Host second;
        ASSERT_TRUE(second.plugin.loadFullPluginState(project));
        const auto after = seenIn(second);
        EXPECT_EQ(after.notes, before.notes);
        EXPECT_EQ(after.scenes, before.scenes);
        EXPECT_EQ(after.piece, "Piece/Lane 1/Lane 2///////Passage 1");
    }
}

// GV22. Where the piece starts and whether it repeats, as the page sets them.
TEST(PieceInController, AStartChosenInSevenEightStaysWhereItIs) {
    Host host;
    auto& controller = host.plugin.controller();
    HostEar ear;
    controller.setComponentHandler(&ear);
    ASSERT_TRUE(controller.loadSpec(pieceOf(3), "a.json").ok);
    const int dirty = ear.dirty;
    host.plugin.setHostTimeSignature(7, 8);
    host.play(1);
    controller.setPieceStart(3);
    EXPECT_EQ(ear.dirty, dirty + 1) << "the project has changed";
    host.plugin.setHostTimeSignature(4, 4);
    host.play(1);
    controller.setPieceRepeat(true);
    EXPECT_EQ(ear.dirty, dirty + 2);
    EXPECT_EQ(ear.edits, 0);
    host.plugin.clearEvents();
    host.at = 0.0;
    host.playTo(50.0);
    const auto notes = heard(host.plugin);
    ASSERT_FALSE(notes.empty());
    EXPECT_NEAR(std::get<0>(notes.front()), 7.0, 1e-9) << "two bars of 7/8";
    EXPECT_GT(std::get<0>(notes.back()), 35.0) << "the piece is 28 long, and starts again";
    expectSame(notes, wanted(*pieceFrom(pieceOf(3)), {3, 3.5, true}, 0.0, host.at));

    controller.setPieceStart(2);
    EXPECT_EQ(controller.cachedState().piece.playback.barPpq, 4.0) << "chosen again, in the meter there is now";
    controller.setPieceStart(-5);
    EXPECT_EQ(controller.cachedState().piece.playback.startBar, 1);
    controller.setPieceStart(1000000);
    EXPECT_EQ(controller.cachedState().piece.playback.startBar, 9999);
    controller.setComponentHandler(nullptr);
}

TEST(PieceInController, ChoosingIsOneEditTheHostCanRecord) {
    Host host;
    auto& controller = host.plugin.controller();
    HostEar ear;
    controller.setComponentHandler(&ear);
    EXPECT_FALSE(controller.playsPiece());
    ASSERT_TRUE(controller.loadSpec(pieceOf(3), "a.json").ok);
    EXPECT_TRUE(controller.playsPiece());
    controller.choosePiece(false);
    EXPECT_EQ(ear.edits, 3) << "begin, perform and end";
    EXPECT_FALSE(controller.playsPiece());
    controller.setPieceStart(2); // the settings travel with the choice, and must not undo it
    host.choose(false);
    EXPECT_FALSE(seenIn(host).chosen);
    controller.choosePiece(true);
    host.choose(true);
    EXPECT_TRUE(seenIn(host).chosen);
    controller.setComponentHandler(nullptr);
}

// GV21. The page's own words for where the song is, past the 128 beats of the lanes' display.
TEST(PieceInController, ThePageIsToldWhereThePieceIs) {
    Host host;
    auto& controller = host.plugin.controller();
    using Json = nlohmann::json;
    EXPECT_EQ(controller.pieceJson(), "null");
    EXPECT_EQ(controller.piecePositionJson(), "");
    ASSERT_TRUE(controller.loadSpec(kDocument, "song.json").ok); // 8, 3.5 and 6 quarter notes
    const auto described = Json::parse(controller.pieceJson());
    EXPECT_EQ(described["label"], "song");
    EXPECT_EQ(described["entries"].size(), 3u);
    controller.setPieceStart(41); // at 160
    const auto at = [&](double song, bool playing) {
        host.plugin.processBlock(song, kTempo, playing);
        return Json::parse(controller.piecePositionJson());
    };
    EXPECT_EQ(at(159.0, true)["where"], "before");
    EXPECT_EQ(at(168.5, true), Json::parse(R"({"where":"playing","entry":1,"pass":0,"ppq":0.5})"));
    EXPECT_EQ(at(171.5, false)["entry"], 2) << "also while the song stands still";
    EXPECT_EQ(at(177.5, true)["where"], "ended");
    controller.setPieceRepeat(true);
    EXPECT_EQ(at(177.5, true)["pass"], 1);
    controller.choosePiece(false);
    EXPECT_EQ(controller.piecePositionJson(), "");
    EXPECT_NE(controller.pieceJson(), "null") << "it is there to go back to";
    ASSERT_TRUE(controller.undoSpec().ok);
    EXPECT_EQ(controller.pieceJson(), "null");
}

TEST(PieceInController, AProjectShowsItsPieceByName) {
    Host first;
    ASSERT_TRUE(first.plugin.controller().loadSpec(kDocument, "song.json").ok);
    first.play(1);
    Host second;
    ASSERT_TRUE(second.plugin.loadFullPluginState(projectOf(first)));
    EXPECT_EQ(second.plugin.controller().pieceJson(), first.plugin.controller().pieceJson());
}

// groove-spec-v2 M003/S03.
namespace {

// A DAW that gives the audio thread what a person's edits set, as a real one does.
struct Daw : HostEar {
    PolyTestHost& plugin;
    explicit Daw(PolyTestHost& host) : plugin(host) { plugin.controller().setComponentHandler(this); }
    ~Daw() { plugin.controller().setComponentHandler(nullptr); }
    Steinberg::tresult PLUGIN_API performEdit(Steinberg::Vst::ParamID id, Steinberg::Vst::ParamValue value) override {
        plugin.injectParamChangeThroughProcess(id, value);
        return HostEar::performEdit(id, value);
    }
};

// What a groove plays in a host that has nothing else.
std::vector<Note> aloneFor(const poly::GrooveState& groove, double quarters) {
    Host host;
    SceneState scenes{};
    scenes.sceneA = groove;
    host.open(scenes);
    host.plugin.clearEvents();
    host.playTo(quarters);
    return heard(host.plugin);
}

} // namespace

TEST(CopiedPassage, PlaysInItsSceneAndCanBeEdited) {
    for (const int passage : {0, 1}) {
        for (const int scene : {0, 1}) {
            for (const auto select : {poly::SceneSelect::A, poly::SceneSelect::B, poly::SceneSelect::Morph}) {
                SCOPED_TRACE(std::to_string(passage) + " to " + std::to_string(scene));
                Host host;
                const Daw daw(host.plugin);
                auto& controller = host.plugin.controller();
                controller.chooseScene(select);
                ASSERT_TRUE(controller.loadSpec(kDocument, "my.song.json").ok);
                const auto piece = seenIn(host);
                EXPECT_TRUE(piece.chosen);

                const auto result = controller.copyPassage(passage, scene);
                ASSERT_TRUE(result.ok);
                EXPECT_FALSE(result.isPiece);
                EXPECT_EQ(result.scene, scene);
                const auto copied = seenIn(host);
                EXPECT_FALSE(copied.chosen);
                EXPECT_EQ(copied.notes,
                          aloneFor(controller.heldPiece().piece->passages[static_cast<std::size_t>(passage)], 8.0));
                EXPECT_GT(copied.notes.size(), 5u);
                EXPECT_EQ(controller.presetLabel(), passage == 0 ? "my.song: A" : "my.song: B");
                EXPECT_EQ(controller.laneName(0), "kick");
                EXPECT_EQ(controller.laneName(1), "hat");
                EXPECT_DOUBLE_EQ(controller.getParamNormalized(poly::ParamIDs::kSceneSelect), scene * 0.5);
                host.play(1); // a plug-in saves once for each block, and seenIn() has saved
                EXPECT_EQ(static_cast<int>(host.plugin.savedScenes().select), scene);

                // An edit of the scene is heard, and the piece plays what it did.
                auto& step = controller.mutableActiveScene().lanes[0].fixedPattern[1];
                step = !step;
                controller.sendTimelinePattern(0);
                EXPECT_NE(seenIn(host).notes, copied.notes);
                controller.choosePiece(true);
                EXPECT_EQ(seenIn(host).notes, piece.notes);
            }
        }
    }
}

TEST(CopiedPassage, GoingBackRestoresTheSceneAndThePiece) {
    Host host;
    const Daw daw(host.plugin);
    auto& controller = host.plugin.controller();
    ASSERT_TRUE(controller.loadSpec(grooveOf(3), "groove.json").ok);
    const auto groove = seenIn(host);
    ASSERT_TRUE(controller.loadSpec(kDocument, "song.json").ok);
    const auto piece = seenIn(host);
    ASSERT_TRUE(controller.copyPassage(1, 0).ok);
    const auto back = controller.undoSpec();
    ASSERT_TRUE(back.ok);
    EXPECT_EQ(back.scene, 0);
    EXPECT_EQ(seenIn(host), piece);
    controller.choosePiece(false);
    const auto now = seenIn(host);
    EXPECT_EQ(now.notes, groove.notes);
    EXPECT_EQ(now.scenes, groove.scenes);
    EXPECT_FALSE(now.chosen);
    EXPECT_FALSE(controller.undoSpec().ok);
}

TEST(CopiedPassage, WithoutThatPassageNothingChanges) {
    Host host;
    HostEar ear;
    auto& controller = host.plugin.controller();
    controller.setComponentHandler(&ear);
    EXPECT_FALSE(controller.copyPassage(0, 0).ok);
    ASSERT_TRUE(controller.loadSpec(kDocument, "song.json").ok);
    const auto before = seenIn(host);
    for (const auto& [passage, scene] : {std::pair{2, 0}, {-1, 1}, {0, 2}})
        EXPECT_FALSE(controller.copyPassage(passage, scene).ok);
    EXPECT_EQ(seenIn(host), before);
    EXPECT_EQ(ear.edits, 0);
    controller.setComponentHandler(nullptr);
}

TEST(ExportedPiece, IsTheWholePieceWhereverItStarts) {
    Host host;
    auto& controller = host.plugin.controller();
    const auto scenes = [&](int lane) {
        const auto* seen = controller.uiSnapshot();
        return poly::renderPatternToSMF(controller.cachedState(), seen->captureBars.load(), 97.5, 4, 4, lane);
    };
    host.plugin.processBlock(0.0, 97.5, true);
    EXPECT_EQ(controller.renderExport(-1), scenes(-1));
    EXPECT_EQ(controller.renderExport(1), scenes(1));
    EXPECT_NE(scenes(1), scenes(-1));

    ASSERT_TRUE(controller.loadSpec(kDocument, "song.json").ok);
    const auto whole = poly::renderPieceToSMF(*controller.heldPiece().piece, controller.heldPiece().laneNames, 97.5);
    EXPECT_NE(whole, scenes(-1));
    EXPECT_EQ(controller.renderExport(-1), whole);
    controller.setPieceStart(9);
    controller.setPieceRepeat(true);
    EXPECT_EQ(controller.renderExport(-1), whole);
    controller.choosePiece(false);
    EXPECT_EQ(controller.renderExport(-1), scenes(-1)) << "a piece that is loaded and not chosen";
}
