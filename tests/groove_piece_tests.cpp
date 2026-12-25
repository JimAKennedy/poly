// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2024-2026 Jim Kennedy

// groove-spec-v2 M002/S01. A groove-spec document with an arrangement becomes a piece, or a
// list of every reason it cannot. How a piece sounds is in groove_spec_conformance_tests.cpp.
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <tuple>
#include <utility>
#include <variant>
#include <vector>

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include "poly/constraint.h"
#include "poly/engine.h"
#include "poly/groove_spec.h"
#include "poly/macro.h"
#include "poly/piece.h"
#include "poly/piece_json.h"
#include "poly/presets.h"
#include "poly/scene.h"
#include "poly/state_io.h"
#include "poly/types.h"

namespace {

using Json = nlohmann::ordered_json;

Json play(const std::string& lane, int hits = 1, int period = 4) {
    return {{"play", {{"lane", lane}, {"pattern", {{"euclid", {hits, period}}}}}}};
}

// A document with these lanes, all in sixteenths, and no passages yet.
Json documentOf(const std::vector<std::string>& lanes) {
    Json document = {{"schemaVersion", 2}, {"ensemble", {{"lanes", Json::object()}}}};
    for (const auto& lane : lanes)
        document["ensemble"]["lanes"][lane] = {{"pulse", "1/16"}};
    document["passages"] = Json::object();
    document["arrangement"] = Json::array();
    return document;
}

void addPassage(Json& document, const std::string& name, const std::vector<std::string>& lanes) {
    Json statements = Json::array();
    for (const auto& lane : lanes)
        statements.push_back(play(lane));
    document["passages"][name] = {{"statements", statements}};
}

void addEntry(Json& document, const std::string& passage, int64_t pulses, const std::string& of) {
    document["arrangement"].push_back({{"passage", passage}, {"pulses", pulses}, {"of", of}});
}

// This many passages of one lane, and this many entries, which last `pulses` in all.
Json sized(int passages, int entries, int64_t pulses) {
    Json document = documentOf({"kick"});
    for (int i = 0; i < passages; ++i)
        addPassage(document, "p" + std::to_string(i), {"kick"});
    for (int i = 0; i + 1 < entries; ++i)
        addEntry(document, "p0", 1, "kick");
    addEntry(document, "p0", pulses - (entries - 1), "kick");
    return document;
}

poly::LoadedPiece loaded(const Json& document) {
    auto result = poly::loadGroovePiece(document.dump());
    if (const auto* refusals = std::get_if<std::vector<poly::SpecRefusal>>(&result)) {
        ADD_FAILURE() << "refused: " << (refusals->empty() ? "no reason" : refusals->front().reason);
        return {std::make_shared<poly::Piece>(), {}, {}, {}, {}};
    }
    return std::get<poly::LoadedPiece>(std::move(result));
}

std::vector<poly::SpecRefusal> refusals(const std::string& document) {
    auto result = poly::loadGroovePiece(document);
    if (auto* list = std::get_if<std::vector<poly::SpecRefusal>>(&result))
        return std::move(*list);
    return {};
}

std::vector<std::string> kinds(const std::vector<poly::SpecRefusal>& list) {
    std::vector<std::string> found;
    for (const auto& refusal : list)
        found.push_back(refusal.kind);
    return found;
}

// Expects one refusal of this kind, whose reason names what is needed and the limit.
void expectLimit(const Json& document, const std::string& kind, const std::string& needs, const std::string& limit) {
    const auto found = refusals(document.dump());
    ASSERT_EQ(kinds(found), std::vector<std::string>{kind});
    EXPECT_NE(found[0].reason.find(needs), std::string::npos) << found[0].reason;
    EXPECT_NE(found[0].reason.find(limit), std::string::npos) << found[0].reason;
}

constexpr int64_t kLongest = int64_t{poly::kMaxPieceWholeNotes} * 16; // in sixteenths

} // namespace

// GV05. The README's piece, against what groove-spec's own case says it is.
TEST(GroovePiece, LoadsTheReadmesPiece) {
    std::ifstream file(GROOVE_SPEC_DIR "/conformance/arrangement-a8-b12-a4.json", std::ios::binary);
    ASSERT_TRUE(file.good());
    const Json item = Json::parse(std::string{std::istreambuf_iterator<char>(file), {}});
    const auto spec = loaded(item.at("document"));
    const auto& piece = *spec.piece;

    EXPECT_EQ(spec.passageNames, (std::vector<std::string>{"A", "B"}));
    EXPECT_EQ(spec.laneNames[0], "kick");
    EXPECT_EQ(spec.laneNames[1], "hat");
    EXPECT_EQ(spec.laneNames[2], "");
    ASSERT_EQ(piece.passageCount, 2);
    for (size_t p = 0; p < 2; ++p) {
        const Json& lanes = item.at("expect").at("passages").at(spec.passageNames[p]).at("lanes");
        EXPECT_EQ(piece.passages[p].activeLaneCount, 2);
        for (size_t l = 0; l < 2; ++l) {
            const auto& lane = piece.passages[p].lanes[l];
            const auto onsets = lanes.at(spec.laneNames[l]).at("onsets").get<std::vector<int>>();
            const int period = lanes.at(spec.laneNames[l]).at("period").get<int>();
            EXPECT_TRUE(lane.active);
            EXPECT_EQ(lane.cycle.subdivision, 16);
            for (int step = 0; step < period; ++step)
                EXPECT_EQ(lane.fixedPattern[static_cast<size_t>(step % lane.cycle.steps)],
                          std::count(onsets.begin(), onsets.end(), step) == 1)
                    << spec.passageNames[p] << " " << spec.laneNames[l] << " " << step;
        }
    }

    ASSERT_EQ(piece.entryCount, 3);
    const std::vector<int> passages = {0, 1, 0};
    const std::vector<double> starts = {0.0, 32.0, 80.0};
    const std::vector<double> lengths = {32.0, 48.0, 16.0};
    for (size_t i = 0; i < 3; ++i) {
        EXPECT_EQ(piece.entries[i].passage, passages[i]);
        EXPECT_EQ(piece.entries[i].startPpq, starts[i]);
        EXPECT_EQ(piece.entries[i].lengthPpq, lengths[i]);
    }
    EXPECT_EQ(piece.lengthPpq, 96.0);
}

// GV06. Each limit is met, and then passed by one.
TEST(GroovePiece, RefusesNinePassages) {
    EXPECT_EQ(loaded(sized(8, 1, 4)).piece->passageCount, 8);
    expectLimit(sized(9, 1, 4), "too-many-passages", "9 passages", "limit is 8"); // eight of them unused
}

TEST(GroovePiece, RefusesSixtyFiveEntries) {
    const auto spec = loaded(sized(1, 64, 100));
    EXPECT_EQ(spec.piece->entryCount, 64);
    EXPECT_EQ(spec.piece->entries[63].startPpq, 63 * 0.25);
    EXPECT_EQ(spec.piece->lengthPpq, 25.0);
    expectLimit(sized(1, 65, 100), "too-many-entries", "65 entries", "limit is 64");
}

TEST(GroovePiece, RefusesAPieceThatIsTooLong) {
    EXPECT_EQ(loaded(sized(1, 2, kLongest)).piece->lengthPpq, 4.0 * poly::kMaxPieceWholeNotes);
    expectLimit(sized(1, 2, kLongest + 1), "too-long", "4097 whole notes", "limit is 4096");
    expectLimit(sized(1, 1, int64_t{16} * 1000000000), "too-long", "1000000000 whole notes", "limit is 4096");
}

TEST(GroovePiece, GivesEveryReasonAtOnce) {
    Json document = sized(9, 65, kLongest + 1);
    document["ensemble"]["lanes"]["triplet"] = {{"pulse", "1/12"}};
    document["passages"]["p8"]["statements"].push_back(play("triplet"));
    EXPECT_EQ(kinds(refusals(document.dump())),
              (std::vector<std::string>{"missing-capability", "too-many-passages", "too-many-entries", "too-long"}));
}

TEST(GroovePiece, RefusesWhatIsNotAPiece) {
    EXPECT_EQ(kinds(refusals(R"({"schemaVersion":1,"ensemble":{"lanes":{}},"statements":[]})")),
              std::vector<std::string>{"no-arrangement"});
    EXPECT_EQ(kinds(refusals("{")), std::vector<std::string>{"malformed"});
    EXPECT_EQ(kinds(refusals(std::string(poly::kMaxSpecBytes + 1, ' '))), std::vector<std::string>{"too-large"});
}

// GV07. A lane is one lane throughout, and every lane of the document counts.
TEST(GroovePiece, CountsEveryLaneOfTheDocument) {
    const std::vector<std::string> names = {"a", "b", "c", "d", "e", "f", "g", "h", "i"};
    Json document = documentOf(names);
    addPassage(document, "first", {names.begin(), names.begin() + 5});
    addPassage(document, "second", {names.begin() + 5, names.end()});
    addEntry(document, "first", 16, "a");
    const auto found = refusals(document.dump());
    ASSERT_EQ(kinds(found), std::vector<std::string>{"missing-capability"});
    EXPECT_NE(found[0].reason.find("9 lanes"), std::string::npos) << found[0].reason;
}

TEST(GroovePiece, ALaneKeepsItsPlaceNoteAndName) {
    Json document = documentOf({"snare", "kick", "a-very-long-lane-name"});
    addPassage(document, "first", {"a-very-long-lane-name", "kick"}); // not the first lane, nor in order
    addPassage(document, "second", {"kick", "snare"});
    addPassage(document, "rest", {});
    addEntry(document, "first", 16, "kick");
    addEntry(document, "rest", 16, "kick");
    addEntry(document, "second", 16, "kick");
    const auto spec = loaded(document);

    EXPECT_EQ(spec.laneNames[0], "snare");
    EXPECT_EQ(spec.laneNames[1], "kick");
    EXPECT_EQ(spec.laneNames[2], "a-very-long-lan");
    EXPECT_EQ(spec.notices.size(), 1u);
    const std::vector<std::vector<bool>> plays = {{false, true, true}, {true, true, false}, {false, false, false}};
    for (size_t p = 0; p < 3; ++p) {
        const auto& groove = spec.piece->passages[p];
        EXPECT_EQ(groove.activeLaneCount, 3);
        EXPECT_EQ(groove.lanes[0].midiNote, 38);
        EXPECT_EQ(groove.lanes[1].midiNote, 36);
        EXPECT_EQ(groove.lanes[2].midiNote, spec.piece->passages[0].lanes[2].midiNote);
        for (size_t l = 0; l < 3; ++l) {
            EXPECT_EQ(groove.lanes[l].id, static_cast<int>(l));
            EXPECT_EQ(groove.lanes[l].active, plays[p][l]) << p << " " << l;
        }
    }
}

// Until a person can play a piece, loading one says that Poly does not.
TEST(GroovePiece, IsStillRefusedAsAGroove) {
    const auto result = poly::loadGrooveSpec(sized(1, 1, 16).dump());
    const auto* found = std::get_if<std::vector<poly::SpecRefusal>>(&result);
    ASSERT_NE(found, nullptr);
    ASSERT_EQ(kinds(*found), std::vector<std::string>{"missing-capability"});
    EXPECT_NE((*found)[0].reason.find("arrangement"), std::string::npos) << (*found)[0].reason;
}

// How long a bar of each passage is, so that a page can count an entry in bars.
TEST(GroovePiece, KnowsABarOfEachPassage) {
    Json document = documentOf({"kick"});
    addPassage(document, "four", {"kick"});
    addPassage(document, "seven", {"kick"});
    addPassage(document, "none", {"kick"});
    document["passages"]["four"]["meter"] = "4/4";
    document["passages"]["seven"]["meter"] = {{"groups", {2, 2, 3}}, {"pulse", "1/8"}};
    addEntry(document, "four", 16, "kick");
    EXPECT_EQ(loaded(document).passageBarPpq, (std::vector<double>{4.0, 3.5, 0.0}));
}

namespace {

// Everything a load can change, in a host that has been used.
struct Used {
    poly::SceneState scenes{};
    poly::LoadedPiece held;
    poly::SpecUndo undo;

    Used() {
        scenes.sceneA = poly::makeFactoryPreset(3);
        scenes.sceneB = poly::makeFactoryPreset(9);
        scenes.chain.enabled = true;
        scenes.chain.entryCount = 2;
        scenes.piece.playback = {5, 3.5, true};
    }
    poly::SpecOutcome load(const Json& document) { return poly::loadSpecDocument(scenes, held, undo, document.dump()); }
    bool goBack() { return poly::undoSpecDocument(scenes, held, undo); }
};

// What is saved of the scenes, with what a piece is known by.
struct Seen {
    std::vector<uint8_t> scenes;
    bool chosen = false;
    int startBar = 0;
    double barPpq = 0.0;
    bool repeat = false;
    const poly::Piece* piece = nullptr;
    std::vector<std::string> passageNames;

    explicit Seen(const Used& host)
        : chosen(host.scenes.piece.chosen), startBar(host.scenes.piece.playback.startBar),
          barPpq(host.scenes.piece.playback.barPpq), repeat(host.scenes.piece.playback.repeat),
          piece(host.held.piece.get()), passageNames(host.held.passageNames) {
        // The settings of a piece are compared by name, above.
        poly::SceneState plain = host.scenes;
        plain.piece = {};
        EXPECT_TRUE(poly::writeSceneState(
            [this](const void* data, std::size_t size) {
                const auto* bytes = static_cast<const uint8_t*>(data);
                scenes.insert(scenes.end(), bytes, bytes + size);
                return true;
            },
            plain));
    }
    bool operator==(const Seen&) const = default;
};

Json grooveOf(const std::string& lane) {
    return {{"schemaVersion", 1},
            {"ensemble", {{"lanes", {{lane, {{"pulse", "1/16"}}}}}}},
            {"statements", Json::array({play(lane, 3, 8)})}};
}

Json pieceOf(const std::string& passage) {
    Json document = documentOf({"kick"});
    addPassage(document, passage, {"kick"});
    addEntry(document, passage, 16, "kick");
    return document;
}

} // namespace

TEST(LoadingADocument, APieceIsChosenAndTouchesNoScene) {
    for (const auto select : {poly::SceneSelect::A, poly::SceneSelect::B, poly::SceneSelect::Morph}) {
        Used host;
        host.scenes.select = select;
        const Seen before(host);
        const auto outcome = host.load(pieceOf("verse"));
        ASSERT_TRUE(outcome.refusals.empty());
        EXPECT_TRUE(outcome.isPiece);
        const Seen after(host);
        EXPECT_EQ(after.scenes, before.scenes);
        EXPECT_TRUE(after.chosen);
        EXPECT_EQ(after.passageNames, std::vector<std::string>{"verse"});
        EXPECT_EQ(after.startBar, 5) << "the start stays where it was put";
        EXPECT_EQ(after.barPpq, 3.5);
        EXPECT_TRUE(after.repeat);
        EXPECT_EQ(outcome.laneNames[0], "kick");
    }
}

TEST(LoadingADocument, AGrooveChoosesTheScenesAndLeavesThePiece) {
    Used host;
    ASSERT_TRUE(host.load(pieceOf("verse")).refusals.empty());
    const auto* piece = host.held.piece.get();
    const auto outcome = host.load(grooveOf("hat"));
    ASSERT_TRUE(outcome.refusals.empty());
    EXPECT_FALSE(outcome.isPiece);
    EXPECT_FALSE(host.scenes.piece.chosen);
    EXPECT_EQ(host.held.piece.get(), piece);
    EXPECT_EQ(host.held.passageNames, std::vector<std::string>{"verse"});
    EXPECT_EQ(host.scenes.sceneA.activeLaneCount, 1);
}

// GV16. Whatever was there, one step back restores it, and there is one step only.
TEST(LoadingADocument, GoesBackOverEveryPairing) {
    const std::vector<std::pair<std::string, Json>> documents = {{"groove", grooveOf("hat")},
                                                                 {"piece", pieceOf("new")}};
    for (const std::string first : {"nothing", "groove", "piece", "piece, then the scenes"}) {
        for (const auto& [second, document] : documents) {
            SCOPED_TRACE(second + " over " + first);
            Used host;
            if (first == "groove")
                ASSERT_TRUE(host.load(grooveOf("clap")).refusals.empty());
            if (first.starts_with("piece"))
                ASSERT_TRUE(host.load(pieceOf("old")).refusals.empty());
            if (first == "piece, then the scenes")
                host.scenes.piece.chosen = false;
            const Seen before(host);
            ASSERT_TRUE(host.load(document).refusals.empty());
            EXPECT_FALSE(Seen(host) == before);
            EXPECT_TRUE(host.goBack());
            EXPECT_TRUE(Seen(host) == before);
            EXPECT_FALSE(host.goBack());
            EXPECT_TRUE(Seen(host) == before);
        }
    }
}

TEST(LoadingADocument, ARefusalChangesNothingAndKeepsTheWayBack) {
    Used host;
    const Seen first(host);
    ASSERT_TRUE(host.load(pieceOf("verse")).refusals.empty());
    const Seen before(host);
    Json noSuchLane = pieceOf("verse");
    noSuchLane["passages"]["verse"]["statements"][0]["play"]["lane"] = "nobody";
    for (const Json& document : {sized(9, 1, 16), noSuchLane, Json("not a document")}) {
        EXPECT_FALSE(host.load(document).refusals.empty());
        EXPECT_TRUE(Seen(host) == before);
    }
    host.scenes.select = poly::SceneSelect::Morph;
    const auto outcome = host.load(grooveOf("hat"));
    EXPECT_EQ(kinds(outcome.refusals), std::vector<std::string>{"no-single-scene"});
    host.scenes.select = poly::SceneSelect::A;
    EXPECT_TRUE(Seen(host) == before);
    EXPECT_TRUE(host.goBack());
    EXPECT_TRUE(Seen(host) == first);
}

// groove-spec-v2 M003/S02 (GV21). What the page is told, which it can show without the engine.
TEST(PieceJson, DescribesEveryPassageAndEntry) {
    Json document = documentOf({"kick", "a-very-long-name-for-a-lane", "bell"});
    document["ensemble"]["lanes"]["bell"] = {{"pulse", "1/8"}};
    addPassage(document, "four", {"kick", "a-very-long-name-for-a-lane"});
    document["passages"]["four"]["meter"] = "4/4";
    document["passages"]["seven"] = {
        {"meter", {{"groups", {2, 2, 3}}, {"pulse", "1/8"}}},
        {"statements",
         {{{"play", {{"lane", "bell"}, {"pattern", {{"euclid", {3, 7}}}}, {"accent", {{"residue", {7, {0}}}}}}}}}}};
    document["passages"]["rest"] = {{"statements", Json::array()}};
    addEntry(document, "four", 16, "kick");
    addEntry(document, "seven", 7, "bell");
    addEntry(document, "rest", 3, "kick");
    const auto spec = loaded(document);
    const Json found = Json::parse(poly::pieceToJson(spec, "Tom & \"Jo\" <b>"));

    EXPECT_EQ(found.at("label"), "Tom & \"Jo\" <b>");
    EXPECT_EQ(found.at("lengthPpq"), 8.25);
    EXPECT_EQ(found.at("laneNames"), Json({spec.laneNames[0], spec.laneNames[1], spec.laneNames[2]}));
    EXPECT_EQ(found.at("laneNotes"),
              Json({spec.piece->passages[0].lanes[0].midiNote, spec.piece->passages[0].lanes[1].midiNote,
                    spec.piece->passages[0].lanes[2].midiNote}));
    ASSERT_EQ(found.at("passages").size(), 3u);
    const Json& four = found.at("passages")[0];
    EXPECT_EQ(four.at("name"), "four");
    EXPECT_EQ(four.at("barPpq"), 4.0);
    ASSERT_EQ(four.at("lanes").size(), 2u);
    EXPECT_EQ(four.at("lanes")[1].at("lane"), 1);
    EXPECT_EQ(four.at("lanes")[1].at("pattern"), Json({1, 0, 0, 0}));
    EXPECT_EQ(four.at("lanes")[1].at("accents"), Json({0, 0, 0, 0}));
    const Json& seven = found.at("passages")[1];
    EXPECT_EQ(seven.at("barPpq"), 3.5);
    ASSERT_EQ(seven.at("lanes").size(), 1u);
    const Json& bell = seven.at("lanes")[0];
    EXPECT_EQ(bell.at("lane"), 2);
    EXPECT_EQ(bell.at("subdivision"), 8);
    EXPECT_EQ(bell.at("pattern").size(), 7u);
    EXPECT_GT(bell.at("accents")[0].get<double>(), 1.0) << "the strongest accent is a little over 1";
    EXPECT_EQ(found.at("passages")[2].at("lanes"), Json::array());
    EXPECT_EQ(found.at("passages")[2].at("barPpq"), 0);
    EXPECT_EQ(found.at("entries"), Json::parse(R"([{"passage":0,"lengthPpq":4},{"passage":1,"lengthPpq":3.5},
                                                   {"passage":2,"lengthPpq":0.75}])"));
}

TEST(PieceJson, SaysWhenThereIsNoneAndWhereOneIs) {
    EXPECT_EQ(poly::pieceToJson({}, "x"), "null");
    EXPECT_EQ(poly::piecePositionToJson({}), R"({"where":"before","entry":0,"pass":0,"ppq":0})");
    EXPECT_EQ(poly::piecePositionToJson({poly::PiecePosition::Where::Playing, 3, 12, 1.25}),
              R"({"where":"playing","entry":3,"pass":12,"ppq":1.25})");
    EXPECT_EQ(poly::piecePositionToJson({poly::PiecePosition::Where::Ended, 1, 0, 4.0}),
              R"({"where":"ended","entry":1,"pass":0,"ppq":4})");
}

namespace {

// Two passages which differ in hits, accents and lanes, in both places they can go.
Json twoPassages() {
    Json document = documentOf({"kick", "hat"});
    document["passages"]["A"] = {{"statements", Json::array({play("kick", 3, 8), play("hat", 5, 16)})}};
    document["passages"]["B"] = {{"statements", Json::array({play("hat", 1, 3)})}};
    document["passages"]["B"]["statements"][0]["play"]["accent"] = {{"residue", {6, {0}}}};
    addEntry(document, "A", 16, "kick");
    addEntry(document, "B", 24, "kick");
    return document;
}

using Heard = std::vector<std::tuple<double, int, float, int>>; // place, pitch, velocity, lane

Heard playedBy(const poly::GrooveState& groove) {
    Heard notes;
    poly::Engine engine;
    poly::NoteEventBuffer block;
    poly::TransportContext tc{};
    tc.playing = true;
    const auto resolved = poly::resolveConstraints(groove, poly::resolveMacros(groove));
    for (int beat = 0; beat < 24; ++beat) {
        tc.ppqStart = beat;
        tc.ppqEnd = beat + 1;
        block.clear();
        engine.renderRange(tc, resolved, block);
        for (std::size_t i = 0; i < block.count; ++i) {
            const auto& note = block.events[i];
            notes.emplace_back(note.ppqPosition, note.pitch, note.velocity, note.laneIndex);
        }
    }
    return notes;
}

} // namespace

TEST(CopyingAPassage, MakesItAnOrdinaryGrooveInOneScene) {
    for (const int passage : {0, 1}) {
        for (const int scene : {0, 1}) {
            for (const auto select : {poly::SceneSelect::A, poly::SceneSelect::B, poly::SceneSelect::Morph}) {
                Used host;
                host.scenes.select = select;
                ASSERT_TRUE(host.load(twoPassages()).refusals.empty());
                const Seen before(host);
                const Heard other = playedBy(scene == 0 ? host.scenes.sceneB : host.scenes.sceneA);

                ASSERT_TRUE(poly::copyPassage(host.scenes, host.held, host.undo, passage, scene));
                EXPECT_EQ(host.scenes.select, scene == 0 ? poly::SceneSelect::A : poly::SceneSelect::B);
                EXPECT_FALSE(host.scenes.piece.chosen);
                auto& copied = scene == 0 ? host.scenes.sceneA : host.scenes.sceneB;
                const Heard notes = playedBy(copied);
                EXPECT_EQ(notes.size(), passage == 0 ? 66u : 32u);
                EXPECT_EQ(notes, playedBy(host.held.piece->passages[static_cast<std::size_t>(passage)]));
                EXPECT_EQ(playedBy(scene == 0 ? host.scenes.sceneB : host.scenes.sceneA), other);

                // An edit reaches the scene and not the piece.
                const auto* piece = host.held.piece.get();
                copied.lanes[1].fixedPattern[1] = !copied.lanes[1].fixedPattern[1];
                EXPECT_NE(playedBy(copied), notes);
                EXPECT_EQ(playedBy(piece->passages[static_cast<std::size_t>(passage)]), notes);
                EXPECT_EQ(piece, before.piece);

                ASSERT_TRUE(host.goBack());
                host.scenes.select = select; // which going back leaves alone
                EXPECT_TRUE(Seen(host) == before);
                EXPECT_FALSE(host.goBack()) << "there is one step back, not two";
            }
        }
    }
}

TEST(CopyingAPassage, WithoutThatPassageOrSceneChangesNothing) {
    Used host;
    const Seen none(host);
    EXPECT_FALSE(poly::copyPassage(host.scenes, host.held, host.undo, 0, 0));
    EXPECT_TRUE(Seen(host) == none);
    ASSERT_TRUE(host.load(twoPassages()).refusals.empty());
    const Seen before(host);
    for (const auto& [passage, scene] : {std::pair{-1, 0}, {2, 0}, {0, -1}, {0, 2}})
        EXPECT_FALSE(poly::copyPassage(host.scenes, host.held, host.undo, passage, scene));
    EXPECT_TRUE(Seen(host) == before);
    EXPECT_TRUE(host.undo.isPiece) << "the way back from the load is still there";
}
