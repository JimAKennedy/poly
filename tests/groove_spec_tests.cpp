// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2024-2026 Jim Kennedy

// groove-spec M001. Poly plays groove-spec documents: what it declares it can play
// (S02) and how a document becomes a groove (S03). The rendered notes are compared
// with groove-spec's own cases in groove_spec_conformance_tests.cpp.
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include <groovespec/capabilities.h>
#include <groovespec/perform.h>
#include <gtest/gtest.h>

#include "poly/engine.h"
#include "poly/groove_spec.h"
#include "poly/lane_name.h"
#include "poly/params_def.h"
#include "poly/presets.h"
#include "poly/state_io.h"
#include "poly/types.h"

namespace {

constexpr std::string_view kEmptySpec = R"({"schemaVersion":1,"ensemble":{"lanes":{}},"statements":[]})";

groovespec::Capabilities declared() {
    const auto read = groovespec::readCapabilities(poly::grooveSpecCapabilities());
    if (const auto* error = std::get_if<groovespec::Error>(&read)) {
        ADD_FAILURE() << "Poly's declaration does not read: " << error->message;
        return {};
    }
    return std::get<groovespec::Capabilities>(read);
}

constexpr uint32_t kSubdivisionOffset = 1; // the core lane parameter named "Subdivision"

// A document from its lanes and its plays, each written as JSON.
std::string spec(const std::string& lanes, const std::string& plays) {
    return R"({"schemaVersion":1,"ensemble":{"lanes":{)" + lanes + R"(}},"statements":[)" + plays + "]}";
}

poly::LoadedSpec loaded(const std::string& document) {
    auto result = poly::loadGrooveSpec(document);
    if (const auto* refusals = std::get_if<std::vector<poly::SpecRefusal>>(&result)) {
        ADD_FAILURE() << "refused: " << (refusals->empty() ? "no reason" : refusals->front().reason);
        return {};
    }
    return std::get<poly::LoadedSpec>(std::move(result));
}

// The refusals of a document, or none when it loaded.
std::vector<poly::SpecRefusal> refusals(const std::string& document) {
    auto result = poly::loadGrooveSpec(document);
    if (auto* list = std::get_if<std::vector<poly::SpecRefusal>>(&result))
        return std::move(*list);
    return {};
}

bool contains(const std::string& text, const std::string& part) {
    return text.find(part) != std::string::npos;
}

std::vector<poly::NoteEvent> render(const poly::GrooveState& state, double quarterNotes) {
    poly::Engine engine;
    poly::NoteEventBuffer buffer;
    std::vector<poly::NoteEvent> notes;
    for (int block = 0; block * 0.5 < quarterNotes; ++block) {
        poly::TransportContext transport{};
        transport.ppqStart = block * 0.5;
        transport.ppqEnd = (block + 1) * 0.5;
        transport.playing = true;
        engine.renderRange(transport, state, buffer);
        EXPECT_EQ(buffer.droppedCount, 0u);
        notes.insert(notes.end(), buffer.events.begin(),
                     buffer.events.begin() + static_cast<std::ptrdiff_t>(buffer.count));
    }
    return notes;
}

// A document with a lane of each name, in this order.
std::string lanesNamed(const std::vector<std::string>& names) {
    std::string lanes;
    std::string plays;
    for (const auto& name : names) {
        const std::string comma = lanes.empty() ? "" : ",";
        lanes += comma + "\"" + name + R"(":{"pulse":"1/16"})";
        plays += comma + R"({"play":{"lane":")" + name + R"(","pattern":{"euclid":[1,4]}}})";
    }
    return spec(lanes, plays);
}

// The notes given to lanes with these names.
std::vector<int> notesFor(const std::vector<std::string>& names) {
    const auto groove = loaded(lanesNamed(names)).groove;
    std::vector<int> notes;
    for (int lane = 0; lane < groove.activeLaneCount; ++lane)
        notes.push_back(groove.lanes[static_cast<size_t>(lane)].midiNote);
    return notes;
}

// A document whose lanes each play 65,536 pulses in every passage, or one groove of such
// lanes when there are no passages.
std::string heavy(int passages, int lanes) {
    std::string names;
    std::string plays;
    for (int i = 0; i < lanes; ++i) {
        const std::string comma = i == 0 ? "" : ",";
        const std::string lane = "\"l" + std::to_string(i) + "\"";
        names += comma + lane + R"(:{"pulse":"1/16"})";
        plays += comma + R"({"play":{"lane":)" + lane + R"(,"pattern":{"euclid":[65536,65536]}}})";
    }
    if (passages == 0)
        return spec(names, plays);
    std::string written;
    for (int i = 0; i < passages; ++i)
        written += (i == 0 ? "\"p" : ",\"p") + std::to_string(i) + R"(":{"statements":[)" + plays + "]}";
    return R"({"schemaVersion":2,"ensemble":{"lanes":{)" + names + R"(}},"passages":{)" + written +
           R"(},"arrangement":[{"passage":"p0","pulses":16,"of":"l0"}]})";
}

std::vector<uint8_t> saved(const poly::GrooveState& state) {
    std::vector<uint8_t> bytes;
    const auto write = [&bytes](const void* data, size_t size) {
        const auto* first = static_cast<const uint8_t*>(data);
        bytes.insert(bytes.end(), first, first + size);
        return true;
    };
    EXPECT_TRUE(poly::writeGrooveState(write, state));
    return bytes;
}

} // namespace

// PS03. The pinned library links and runs in every build that has these tests.
TEST(GrooveSpec, LibraryPerformsTheEmptySpec) {
    const auto result = groovespec::perform(kEmptySpec, groovespec::Capabilities{});
    ASSERT_TRUE(std::holds_alternative<groovespec::Performance>(result));
    EXPECT_TRUE(std::get<groovespec::Performance>(result).lanes.empty());
}

// PS04. The declaration is the one statement of what Poly plays, so it must be what
// the engine holds.
TEST(GrooveSpec, DeclaresTheEnginesLimits) {
    const auto capabilities = declared();
    EXPECT_EQ(capabilities.maxLanes, std::int64_t{poly::kMaxLanes});
    EXPECT_EQ(capabilities.maxPeriod, std::int64_t{poly::kMaxSteps});
    EXPECT_TRUE(capabilities.accent);
    EXPECT_EQ(capabilities.accentLevels, 4);
    EXPECT_TRUE(capabilities.arrangement); // a piece; its limits are in piece.h
    const std::set<std::string> versionOne = {"euclid",    "residue",    "cells",  "fixed", "union",
                                              "intersect", "complement", "rotate", "ref"};
    EXPECT_EQ(capabilities.operators, versionOne);
}

// PS04. The plug-in keeps a lane's subdivision in a stepped parameter. A pulse it
// cannot keep would change when the project is saved and loaded, so the declared
// pulses are exactly the values that parameter takes.
TEST(GrooveSpec, DeclaresOnlyPulsesThePluginKeeps) {
    const auto capabilities = declared();
    ASSERT_TRUE(capabilities.pulses.has_value());
    std::vector<std::int64_t> declaredDenominators;
    for (const auto& pulse : *capabilities.pulses) {
        EXPECT_EQ(pulse.num, 1);
        const double stored = poly::params::engineToNormCore(kSubdivisionOffset, static_cast<double>(pulse.den));
        EXPECT_EQ(poly::params::normToEngineCore(kSubdivisionOffset, stored), static_cast<double>(pulse.den))
            << "the plug-in does not keep 1/" << pulse.den;
        declaredDenominators.push_back(pulse.den);
    }
    std::set<std::int64_t> kept;
    for (int i = 0; i <= 1000; ++i)
        kept.insert(static_cast<std::int64_t>(poly::params::normToEngineCore(kSubdivisionOffset, i / 1000.0)));
    std::sort(declaredDenominators.begin(), declaredDenominators.end());
    EXPECT_EQ(declaredDenominators, std::vector<std::int64_t>(kept.begin(), kept.end()));
}

// PS08. A pulse Poly cannot keep is refused by name, not played at the nearest one.
TEST(GrooveSpec, RefusesAPulsePolyDoesNotHave) {
    const auto found =
        refusals(spec(R"("shaker":{"pulse":"1/12"})", R"({"play":{"lane":"shaker","pattern":{"euclid":[2,3]}}})"));
    ASSERT_EQ(found.size(), 1u);
    EXPECT_EQ(found[0].kind, "missing-capability");
    EXPECT_EQ(found[0].lane, "shaker");
    EXPECT_TRUE(contains(found[0].reason, "1/12")) << found[0].reason;
    EXPECT_FALSE(found[0].hasPointer);
}

TEST(GrooveSpec, RefusesAPeriodBeyondSixtyFour) {
    const auto found =
        refusals(spec(R"("bell":{"pulse":"1/16"})",
                      R"({"play":{"lane":"bell","pattern":{"union":[{"residue":[7,[0]]},{"residue":[11,[0]]}]}}})"));
    ASSERT_EQ(found.size(), 1u);
    for (const char* part : {"bell", "77", "64"})
        EXPECT_TRUE(contains(found[0].reason, part)) << found[0].reason;
}

TEST(GrooveSpec, ReportsEveryMissingCapability) {
    const auto found = refusals(spec(R"("a":{"pulse":"1/12"},"b":{"pulse":"1/12"})",
                                     R"({"play":{"lane":"a","pattern":{"euclid":[1,3]}}},
                                        {"play":{"lane":"b","pattern":{"euclid":[2,3]}}})"));
    ASSERT_EQ(found.size(), 2u);
    EXPECT_EQ(found[0].lane, "a");
    EXPECT_EQ(found[1].lane, "b");
}

TEST(GrooveSpec, LocatesTextThatIsNotJson) {
    const auto found = refusals("{");
    ASSERT_EQ(found.size(), 1u);
    EXPECT_FALSE(found[0].hasPointer);
    EXPECT_EQ(found[0].line, 1);
    EXPECT_EQ(found[0].column, 2);
    EXPECT_FALSE(found[0].reason.empty());
}

TEST(GrooveSpec, LocatesAnInvalidPattern) {
    const auto found = refusals(spec(R"("a":{"pulse":"1/16"})", R"({"play":{"lane":"a","pattern":{"euclid":[9,8]}}})"));
    ASSERT_EQ(found.size(), 1u);
    EXPECT_TRUE(found[0].hasPointer);
    EXPECT_TRUE(contains(found[0].pointer, "/statements/0/play/pattern")) << found[0].pointer;
    EXPECT_EQ(found[0].line, 1);
    EXPECT_GT(found[0].column, 1);
}

// PS07. The period as written is 80; the rhythm repeats every 40, and that fits.
TEST(GrooveSpec, FillsALaneFromItsReducedPeriod) {
    const auto lane =
        loaded(spec(R"("a":{"pulse":"1/16"})", R"({"play":{"lane":"a","pattern":{"fixed":[0,40],"steps":80}}})"))
            .groove.lanes[0];
    EXPECT_TRUE(lane.timeline);
    EXPECT_EQ(lane.fixedPatternLength, 40);
    EXPECT_EQ(lane.cycle.steps, 40);
    EXPECT_EQ(lane.hitCount, 1);
    for (int step = 0; step < poly::kMaxSteps; ++step)
        EXPECT_EQ(lane.fixedPattern[static_cast<size_t>(step)], step == 0) << "step " << step;
}

TEST(GrooveSpec, KeepsPulseOrderAndAccents) {
    const auto result = loaded(spec(R"("snare":{"pulse":"1/8"},"kick":{"pulse":"1/16"})",
                                    R"({"play":{"lane":"kick","pattern":{"fixed":[0,3,6,10,12],"steps":16},
                                                "accent":{"fixed":[0,1,10],"steps":16}}},
                                       {"play":{"lane":"snare","pattern":{"fixed":[2,6],"steps":8}}})"));
    ASSERT_EQ(result.groove.activeLaneCount, 2);
    EXPECT_EQ(result.laneNames[0], "snare");
    EXPECT_EQ(result.laneNames[1], "kick");
    EXPECT_EQ(result.laneNames[2], "");
    EXPECT_TRUE(result.notices.empty());
    EXPECT_EQ(result.groove.lanes[0].cycle.subdivision, 8);
    EXPECT_EQ(result.groove.lanes[1].cycle.subdivision, 16);
    // The accent on step 1 meets no hit, so it marks nothing.
    const std::set<int> accented = {0, 10};
    for (int step = 0; step < 16; ++step)
        EXPECT_EQ(result.groove.lanes[1].accents.steps[static_cast<size_t>(step)] > 0.0f, accented.count(step) == 1)
            << "step " << step;
}

// groove-spec-v2 GV01. The velocities of one bar of a lane that hits every sixteenth and
// has this accent, with a second lane that has another.
std::vector<long> velocitiesOf(const std::string& accent, const std::string& other = R"({"residue":[16,[0]]})") {
    const auto hits = R"("pattern":{"euclid":[16,16]},"accent":)";
    const auto groove = loaded(R"({"schemaVersion":2,"ensemble":{"lanes":{"a":{"pulse":"1/16"},"b":{"pulse":"1/16"}}},
                                   "statements":[{"play":{"lane":"a",)" +
                               (hits + accent) + R"(}},{"play":{"lane":"b",)" + (hits + other) + "}}]}")
                            .groove;
    std::vector<long> velocities;
    for (const auto& note : render(groove, 4.0))
        if (note.laneIndex == 0)
            velocities.push_back(std::lround(note.velocity * 127.0f));
    return velocities;
}

// A list of accents on pulses 0, 1, 2 and so on, strongest first.
std::string accentList(int levels) {
    std::string list;
    for (int i = 0; i < levels; ++i)
        list += (i == 0 ? "[" : ",") + (R"({"residue":[16,[)" + std::to_string(i)) + "]]}";
    return list + "]";
}

TEST(GrooveSpec, EachAccentLevelHasItsOwnLoudness) {
    const std::vector<std::vector<long>> wanted = {{110}, {110, 90}, {110, 90, 80}, {110, 90, 80, 72}};
    for (size_t levels = 1; levels <= wanted.size(); ++levels) {
        SCOPED_TRACE(levels);
        auto bar = wanted[levels - 1];
        bar.resize(16, 64);
        EXPECT_EQ(velocitiesOf(accentList(static_cast<int>(levels))), bar);
    }
}

// A level has one loudness, whatever else the document or the lane's own list holds.
TEST(GrooveSpec, ALevelSoundsTheSameInEveryLane) {
    std::vector<long> bar(16, 64);
    bar[0] = 110;
    EXPECT_EQ(velocitiesOf(accentList(1), accentList(3)), bar);
    bar[1] = 90;
    EXPECT_EQ(velocitiesOf(accentList(2), accentList(3)), bar);
    EXPECT_EQ(velocitiesOf(R"([{"residue":[16,[0]]},{"residue":[16,[1]]},{"residue":[16,[0]]}])"), bar);
}

// The strongest accent is stronger than one a person sets, and saving must not cut it down.
TEST(GrooveSpec, SavingKeepsEveryAccentLevel) {
    const auto groove = loaded(R"({"schemaVersion":2,"ensemble":{"lanes":{"a":{"pulse":"1/16"}}},
                                   "statements":[{"play":{"lane":"a","pattern":{"euclid":[16,16]},"accent":)" +
                               accentList(4) + "}}]}")
                            .groove;
    const auto bytes = saved(groove);
    size_t at = 0;
    poly::GrooveState opened;
    ASSERT_TRUE(poly::readGrooveState(
        [&](void* data, size_t size) {
            if (size > bytes.size() - at)
                return false;
            std::memcpy(data, bytes.data() + at, size);
            at += size;
            return true;
        },
        opened));
    EXPECT_EQ(opened.lanes[0].accents.steps, groove.lanes[0].accents.steps);
}

TEST(GrooveSpec, RefusesAFifthAccentLevel) {
    const auto found = refusals(R"({"schemaVersion":2,"ensemble":{"lanes":{"bell":{"pulse":"1/16"}}},
                                    "statements":[{"play":{"lane":"bell","pattern":{"euclid":[16,16]},"accent":)" +
                                accentList(5) + "}}]}");
    ASSERT_EQ(found.size(), 1u);
    EXPECT_EQ(found[0].lane, "bell");
    for (const char* part : {"5 accent levels", "limit is 4"})
        EXPECT_TRUE(contains(found[0].reason, part)) << found[0].reason;
}

// PS09. The document decides everything: no seed and no macro moves, adds, drops or
// re-weights a hit.
TEST(GrooveSpec, NothingVariesAHit) {
    const std::vector<int> onsets = {0, 3, 6, 10, 12};
    auto groove = loaded(spec(R"("a":{"pulse":"1/16"})",
                              R"({"play":{"lane":"a","pattern":{"fixed":[0,3,6,10,12],"steps":16},
                                          "accent":{"fixed":[0,10],"steps":16}}})"))
                      .groove;
    groove.macros = {1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f};
    constexpr int kCycles = 64;
    for (const uint64_t seed : {1u, 2u, 3u}) {
        groove.seed = seed;
        const auto notes = render(groove, kCycles * 4.0);
        ASSERT_EQ(notes.size(), onsets.size() * kCycles) << "seed " << seed;
        std::set<float> plain;
        std::set<float> accented;
        for (size_t i = 0; i < notes.size(); ++i) {
            const int onset = onsets[i % onsets.size()];
            const double cycle = static_cast<double>(i / onsets.size());
            EXPECT_EQ(notes[i].ppqPosition, cycle * 4.0 + onset * 0.25);
            (onset == 0 || onset == 10 ? accented : plain).insert(notes[i].velocity);
        }
        ASSERT_EQ(plain.size(), 1u) << "seed " << seed;
        ASSERT_EQ(accented.size(), 1u) << "seed " << seed;
        EXPECT_EQ(std::lround(*plain.begin() * 127.0f), 64);
        EXPECT_EQ(std::lround(*accented.begin() * 127.0f), 110);
    }
}

// PS07. Loading over a busy groove gives what loading over an empty one gives, saved
// and reopened included.
TEST(GrooveSpec, LoadsTheSameWhateverCameBefore) {
    const auto result = loaded(spec(R"("a":{"pulse":"1/16"})", R"({"play":{"lane":"a","pattern":{"euclid":[3,8]}}})"));
    ASSERT_EQ(result.groove.activeLaneCount, 1);

    poly::GrooveState empty{};
    empty = result.groove;
    poly::GrooveState busy = poly::makeFactoryPreset(0);
    busy.seed = 99;
    busy.lanes[0].envelopeCount = 2;
    busy.lanes[0].humanizeMs = 20.0f;
    busy.lanes[7].swingAmount = 0.6f;
    busy = result.groove;
    EXPECT_EQ(saved(busy), saved(empty));

    // The lanes the document does not name are untouched defaults.
    poly::GrooveState expected{};
    for (int lane = 0; lane < poly::kMaxLanes; ++lane)
        expected.lanes[static_cast<size_t>(lane)].id = lane;
    expected.activeLaneCount = result.groove.activeLaneCount;
    expected.lanes[0] = result.groove.lanes[0];
    EXPECT_EQ(saved(result.groove), saved(expected));

    // Nothing in it is out of range, so opening the saved project changes nothing.
    auto reopened = result.groove;
    poly::sanitizeGrooveState(reopened);
    EXPECT_EQ(saved(reopened), saved(result.groove));
}

// A refused document gives no groove, so there is nothing for a caller to half-apply.
TEST(GrooveSpec, ARefusedDocumentGivesNoGroove) {
    const auto result = poly::loadGrooveSpec("{");
    EXPECT_FALSE(std::holds_alternative<poly::LoadedSpec>(result));
}

// PS10. Every drum name Poly itself uses is a name a document can use.
TEST(GrooveSpec, KnownNamesGetTheirNote) {
    const std::vector<std::pair<std::string, int>> expected = {
        {"kick", 36},  {"rim", 37},       {"snare", 38},  {"clap", 39},    {"hat", 42},
        {"tom", 45},   {"openhat", 46},   {"cymbal", 49}, {"cowbell", 56}, {"bongo", 60},
        {"conga", 63}, {"timbale", 65},   {"agogo", 67},  {"shaker", 70},  {"guiro", 73},
        {"clave", 75}, {"woodblock", 76}, {"cuica", 78},  {"triangle", 81}};
    for (const auto& [name, note] : expected) {
        EXPECT_EQ(notesFor({name}), std::vector<int>{note}) << name;
        EXPECT_EQ(poly::noteLabel(note), name) << "the table in lane_name.cpp calls note " << note << " something else";
    }
    for (const char* spelling : {"Hi-Hat", "hihat", "HAT", "hi_hat"})
        EXPECT_EQ(notesFor({spelling}), std::vector<int>{42}) << spelling;
    EXPECT_EQ(notesFor({"Open-Hat"}), std::vector<int>{46});
}

// A drum name added to Poly's table and not here would silently load as an unknown one.
TEST(GrooveSpec, EveryDrumNamePolyUsesIsKnown) {
    for (int note = 0; note < 128; ++note) {
        const std::string label = poly::noteLabel(note);
        if (label == "perc")
            continue; // the table's word for a note it has no name for
        const auto given = notesFor({label});
        ASSERT_EQ(given.size(), 1u);
        EXPECT_EQ(poly::noteLabel(given[0]), label);
    }
}

TEST(GrooveSpec, UnknownNamesGetUnusedNotes) {
    EXPECT_EQ(notesFor({"kick", "b1", "b2"}), (std::vector<int>{36, 38, 42}));
}

TEST(GrooveSpec, KnownNamesKeepTheirNoteWhateverTheOrder) {
    EXPECT_EQ(notesFor({"b1", "kick"}), (std::vector<int>{38, 36}));
}

TEST(GrooveSpec, NoTwoLanesShareANote) {
    const auto notes = notesFor({"hat", "hihat", "u1", "u2", "u3", "u4", "u5", "u6"});
    EXPECT_EQ(notes.size(), 8u);
    EXPECT_EQ(std::set<int>(notes.begin(), notes.end()).size(), 8u);
    EXPECT_EQ(notes[0], 42);
}

// PS11. The plug-in shows 15 characters of a lane's name.
TEST(GrooveSpec, ShortensALongName) {
    const auto result = loaded(lanesNamed({"abcdefghijklmnopqrst"}));
    EXPECT_EQ(result.laneNames[0], "abcdefghijklmno");
    ASSERT_EQ(result.notices.size(), 1u);
    EXPECT_TRUE(contains(result.notices[0], "\"abcdefghijklmnopqrst\"")) << result.notices[0];
    EXPECT_TRUE(contains(result.notices[0], "\"abcdefghijklmno\"")) << result.notices[0];
    EXPECT_EQ(result.groove.lanes[0].hitCount, 1) << "the rhythm is unchanged";
}

TEST(GrooveSpec, KeepsShortenedNamesApart) {
    const auto result = loaded(lanesNamed({"conga_left_hand_open", "conga_left_hand_slap", "conga_left_hand_tone"}));
    EXPECT_EQ(result.laneNames[0], "conga_left_hand");
    EXPECT_EQ(result.laneNames[1], "conga_left_ha~2");
    EXPECT_EQ(result.laneNames[2], "conga_left_ha~3");
    EXPECT_EQ(result.notices.size(), 3u);
}

// A name that fits is kept, even when a longer one written earlier would be cut to it.
TEST(GrooveSpec, ShortNamesAreUntouched) {
    const auto one = loaded(lanesNamed({"abcdefghijklmno"}));
    EXPECT_EQ(one.laneNames[0], "abcdefghijklmno");
    EXPECT_TRUE(one.notices.empty());

    const auto two = loaded(lanesNamed({"abcdefghijklmnopqrst", "abcdefghijklmno"}));
    EXPECT_EQ(two.laneNames[0], "abcdefghijklm~2");
    EXPECT_EQ(two.laneNames[1], "abcdefghijklmno");
    EXPECT_EQ(two.notices.size(), 1u);
}

// PS12. A spec that names no lanes is a groove, and it is silent.
TEST(GrooveSpec, NoLanesLoadsAsSilence) {
    const auto result = loaded(std::string(kEmptySpec));
    EXPECT_EQ(result.groove.activeLaneCount, 1);
    EXPECT_FALSE(result.groove.lanes[0].active);
    EXPECT_TRUE(render(result.groove, 16.0).empty());
    EXPECT_TRUE(result.notices.empty());
}

// PS13. A small document can ask for far more work than it looks. groove-spec's own
// limits stop it, and the reason reaches the person like any other refusal.
TEST(GrooveSpec, ReportsAPeriodTooLong) {
    const auto found =
        refusals(spec(R"("a":{"pulse":"1/16"})", R"({"play":{"lane":"a","pattern":{"euclid":[1,70000]}}})"));
    ASSERT_EQ(found.size(), 1u);
    EXPECT_EQ(found[0].kind, "period-too-long");
    EXPECT_FALSE(found[0].reason.empty());
}

// Reading comes before groove-spec counts any work, and takes memory in proportion to
// the text. The browser's engine has 16 MB and stops for good when that runs out.
TEST(GrooveSpec, RefusesADocumentThatIsTooLarge) {
    std::string document(kEmptySpec);
    document.append(poly::kMaxSpecBytes - document.size(), ' ');
    loaded(document);

    document += ' ';
    const auto refused = refusals(document);
    ASSERT_EQ(refused.size(), 1u);
    EXPECT_EQ(refused[0].kind, "too-large");
    EXPECT_TRUE(contains(refused[0].reason, "64 KB")) << refused[0].reason;
    EXPECT_TRUE(refused[0].lane.empty());
    EXPECT_FALSE(refused[0].hasPointer);
    EXPECT_EQ(refused[0].line, 0);
}

TEST(GrooveSpec, ReportsTooMuchWork) {
    std::string patterns = R"("n0":{"fixed":[0],"steps":65536})";
    for (int i = 1; i < 600; ++i)
        patterns += ",\"n" + std::to_string(i) + R"(":{"rotate":[{"ref":"n)" + std::to_string(i - 1) + R"("},1]})";
    const auto found = refusals(R"({"schemaVersion":1,"ensemble":{"lanes":{"a":{"pulse":"1/16"}}},"patterns":{)" +
                                patterns + R"(},"statements":[{"play":{"lane":"a","pattern":{"ref":"n599"}}}]})");
    ASSERT_EQ(found.size(), 1u);
    EXPECT_EQ(found[0].kind, "too-much-work");
    EXPECT_FALSE(found[0].reason.empty());
}

// groove-spec-v2 M002/S01 (GV08). groove-spec works out every lane before it checks a limit,
// and the browser's engine has 16 MB. So much work is refused before it takes the memory.
TEST(GrooveSpec, RefusesMoreWorkThanTheBrowserHasMemoryFor) {
    for (const auto& document : {heavy(3, 8), heavy(8, 8), heavy(0, 24)}) {
        const auto refused = refusals(document);
        ASSERT_EQ(refused.size(), 1u);
        EXPECT_EQ(refused[0].kind, "too-much-work") << refused[0].reason;
    }
    // One groove of eight such lanes always loaded. A small arrangement is refused here only
    // for being one: it is no groove, and loadGroovePiece() loads it.
    EXPECT_TRUE(refusals(heavy(0, 8)).empty());
    const auto small = refusals(heavy(1, 1));
    ASSERT_EQ(small.size(), 1u);
    EXPECT_TRUE(contains(small[0].reason, "arrangement")) << small[0].reason;
}
