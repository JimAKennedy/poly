// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2024-2026 Jim Kennedy

// groove-spec-v2 M002/S01. A groove-spec document with an arrangement becomes a piece, or a
// list of every reason it cannot. How a piece sounds is in groove_spec_conformance_tests.cpp.
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include "poly/groove_spec.h"
#include "poly/piece.h"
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
        return {std::make_unique<poly::Piece>(), {}, {}, {}};
    }
    return std::get<poly::LoadedPiece>(std::move(result));
}

std::vector<poly::SpecRefusal> refusals(const std::string& document) {
    auto result = poly::loadGroovePiece(document);
    if (auto* list = std::get_if<std::vector<poly::SpecRefusal>>(&result))
        return std::move(*list);
    return {};
}

std::vector<std::string> kinds(const std::vector<poly::SpecRefusal>& refusals) {
    std::vector<std::string> found;
    for (const auto& refusal : refusals)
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
