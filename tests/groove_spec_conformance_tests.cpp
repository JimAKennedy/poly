// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2024-2026 Jim Kennedy

// groove-spec M001/S04 (PS15). Poly performs groove-spec's own conformance cases, and
// the notes it renders are compared with what each case expects. The cases are read
// from the fetched groove-spec source, so they are always the ones the pin names.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include "poly/engine.h"
#include "poly/groove_spec.h"
#include "poly/types.h"

namespace {

// Keeps an object's members in the order written, which is the order of the lanes.
using Json = nlohmann::ordered_json;

constexpr int kPeriodsRendered = 3;

struct Case {
    std::string name;
    std::string document;
    Json lanes; // what the case expects, or null when it has an arrangement
};

std::string readFile(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    EXPECT_TRUE(file.good()) << path;
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

// The cases in conformance/ that expect a performance, in name order.
std::vector<Case> performingCases() {
    std::vector<Case> cases;
    for (const auto& entry : std::filesystem::directory_iterator(GROOVE_SPEC_DIR "/conformance")) {
        if (entry.path().extension() != ".json")
            continue;
        const Json file = Json::parse(readFile(entry.path()));
        const Json& expect = file.at("expect");
        if (!expect.contains("lanes") && !expect.contains("passages"))
            continue;
        // A case written as raw text or bytes tests the reader; none of those perform.
        // If one ever does, at() throws here and the test fails rather than skips it.
        cases.push_back(
            {file.at("case").get<std::string>(), file.at("document").dump(), expect.value("lanes", Json())});
    }
    std::sort(cases.begin(), cases.end(), [](const Case& a, const Case& b) { return a.name < b.name; });
    return cases;
}

// The documents groove-spec's README shows, which are cases as well. Each is a fenced
// block after a marker; conformance/README.md in that repository defines the form.
std::vector<Case> readmeCases() {
    std::string text = readFile(GROOVE_SPEC_DIR "/README.md");
    text.erase(std::remove(text.begin(), text.end(), '\r'), text.end());
    const auto blockAfter = [&text](const std::string& marker) -> std::string {
        const std::string fence = marker + "\n```json\n";
        const auto start = text.find(fence);
        if (start == std::string::npos)
            return {};
        const auto first = start + fence.size();
        return text.substr(first, text.find("\n```", first) - first);
    };
    std::vector<Case> cases;
    const std::string opening = "<!-- case: ";
    const std::string closing = " document -->";
    for (auto at = text.find(opening); at != std::string::npos; at = text.find(opening, at + 1)) {
        const std::string line = text.substr(at, text.find('\n', at) - at);
        if (line.size() <= opening.size() + closing.size() ||
            line.compare(line.size() - closing.size(), closing.size(), closing) != 0)
            continue;
        const std::string name = line.substr(opening.size(), line.size() - opening.size() - closing.size());
        cases.push_back({name, blockAfter(line),
                         Json::parse(blockAfter("<!-- case: " + name + " expect -->")).value("lanes", Json())});
    }
    return cases;
}

struct ExpectedLane {
    int64_t numerator = 0;
    int64_t denominator = 0;
    int64_t period = 0;
    std::vector<int64_t> onsets;
    std::map<int64_t, int64_t> levels; // of each accented onset, 1 the strongest

    // A pulse is a fraction of a whole note, and the engine counts in quarter notes.
    double pulseQuarters() const { return 4.0 * static_cast<double>(numerator) / static_cast<double>(denominator); }
    double cycleQuarters() const { return static_cast<double>(period) * pulseQuarters(); }
    bool pulseIsDeclared() const {
        static const std::set<int64_t> declared = {1, 2, 4, 8, 16};
        return numerator == 1 && declared.count(denominator) == 1;
    }
};

ExpectedLane expectedLane(const Json& lane) {
    ExpectedLane expected;
    const auto pulse = lane.at("pulse").get<std::string>();
    const auto slash = pulse.find('/');
    expected.numerator = std::stoll(pulse.substr(0, slash));
    expected.denominator = std::stoll(pulse.substr(slash + 1));
    expected.period = lane.at("period").get<int64_t>();
    expected.onsets = lane.at("onsets").get<std::vector<int64_t>>();
    // A case gives `levels`, one for each accented onset, only where they are not all 1.
    const auto accented = lane.at("accented").get<std::vector<int64_t>>();
    const auto levels = lane.value("levels", std::vector<int64_t>(accented.size(), 1));
    EXPECT_EQ(levels.size(), accented.size());
    for (size_t i = 0; i < std::min(accented.size(), levels.size()); ++i)
        expected.levels[accented[i]] = levels[i];
    return expected;
}

// The notes of each lane over this many quarter notes, in time order.
std::array<std::vector<poly::NoteEvent>, poly::kMaxLanes> render(const poly::GrooveState& groove, double quarters) {
    poly::Engine engine;
    poly::NoteEventBuffer buffer;
    std::array<std::vector<poly::NoteEvent>, poly::kMaxLanes> lanes;
    for (int block = 0; block * 0.5 < quarters; ++block) {
        poly::TransportContext transport{};
        transport.ppqStart = block * 0.5;
        transport.ppqEnd = (block + 1) * 0.5;
        transport.playing = true;
        engine.renderRange(transport, groove, buffer);
        EXPECT_EQ(buffer.droppedCount, 0u);
        for (size_t i = 0; i < buffer.count; ++i)
            lanes[static_cast<size_t>(buffer.events[i].laneIndex)].push_back(buffer.events[i]);
    }
    for (auto& notes : lanes)
        std::sort(notes.begin(), notes.end(),
                  [](const poly::NoteEvent& a, const poly::NoteEvent& b) { return a.ppqPosition < b.ppqPosition; });
    return lanes;
}

// The velocities the loader promises for accents, strongest first, by how many levels the
// document has.
long accentVelocity(int64_t level, int64_t levelsInDocument) {
    static const std::vector<std::vector<long>> promised = {{108}, {108, 94}, {108, 99, 89}, {108, 101, 94, 87}};
    return promised.at(static_cast<size_t>(levelsInDocument - 1)).at(static_cast<size_t>(level - 1));
}

// Renders the groove and returns the first way it differs from the case, or "" when
// it does not. It reads notes only, never the pattern the loader stored.
std::string firstDifference(const poly::LoadedSpec& spec, const Json& lanes, int64_t levelsInDocument = 1) {
    double quarters = 1.0;
    for (const auto& [name, lane] : lanes.items())
        quarters = std::max(quarters, kPeriodsRendered * expectedLane(lane).cycleQuarters());
    const auto rendered = render(spec.groove, quarters);

    size_t matched = 0;
    for (const auto& [name, lane] : lanes.items()) {
        // The plug-in shows 15 characters of a name. No case has two long names alike.
        const auto found = std::find(spec.laneNames.begin(), spec.laneNames.end(), name.substr(0, 15));
        if (found == spec.laneNames.end())
            return "no lane is named " + name;
        ++matched;
        const auto expected = expectedLane(lane);
        const double end = kPeriodsRendered * expected.cycleQuarters();
        std::vector<poly::NoteEvent> notes;
        for (const auto& note : rendered[static_cast<size_t>(std::distance(spec.laneNames.begin(), found))])
            if (note.ppqPosition < end - 1e-9)
                notes.push_back(note);

        const size_t perPeriod = expected.onsets.size();
        if (notes.size() != perPeriod * kPeriodsRendered)
            return "lane " + name + " sounds " + std::to_string(notes.size()) + " times, not " +
                   std::to_string(perPeriod * kPeriodsRendered);
        for (size_t i = 0; i < notes.size(); ++i) {
            const int64_t onset = expected.onsets[i % perPeriod];
            const double at = static_cast<double>(i / perPeriod) * expected.cycleQuarters() +
                              static_cast<double>(onset) * expected.pulseQuarters();
            if (std::abs(notes[i].ppqPosition - at) > 1e-9)
                return "lane " + name + " sounds at " + std::to_string(notes[i].ppqPosition) + ", not at " +
                       std::to_string(at);
            const long velocity = std::lround(notes[i].velocity * 127.0f);
            const auto level = expected.levels.find(onset);
            const long wanted = level == expected.levels.end() ? 80 : accentVelocity(level->second, levelsInDocument);
            if (velocity != wanted)
                return "lane " + name + " pulse " + std::to_string(onset) + " has velocity " +
                       std::to_string(velocity) + ", not " + std::to_string(wanted);
        }
    }
    for (size_t i = 0; i < rendered.size(); ++i)
        if (!rendered[i].empty() && i >= lanes.size())
            return "lane " + std::to_string(i) + " sounds and the case does not name it";
    return matched == lanes.size() ? "" : "a lane was not compared";
}

// How many accents the document's longest list has, and 1 where it has no list.
int64_t accentLevels(const std::string& document) {
    size_t most = 1;
    const Json written = Json::parse(document); // named, so that it outlives the loop
    for (const auto& statement : written.at("statements")) {
        const Json& play = statement.at("play");
        if (play.contains("accent") && play.at("accent").is_array())
            most = std::max(most, play.at("accent").size());
    }
    return static_cast<int64_t>(most);
}

// What Poly must refuse in a case that performs, as "lane: what", sorted. It is read from
// the document, and a lane needs as many accent levels as its accent list has items.
std::vector<std::string> wantedRefusals(const Case& item) {
    if (item.lanes.is_null())
        return {": arrangement"};
    std::vector<std::string> wanted;
    const Json document = Json::parse(item.document);
    for (const auto& statement : document.at("statements")) {
        const Json& play = statement.at("play");
        const auto lane = play.at("lane").get<std::string>();
        if (play.contains("accent") && play.at("accent").is_array() && play.at("accent").size() > 4)
            wanted.push_back(lane + ": accent levels");
        if (!expectedLane(item.lanes.at(lane)).pulseIsDeclared())
            wanted.push_back(lane + ": pulse");
    }
    std::sort(wanted.begin(), wanted.end());
    return wanted;
}

std::vector<std::string> refusalsFound(const Case& item, const std::vector<poly::SpecRefusal>& refusals) {
    std::vector<std::string> found;
    for (const auto& refusal : refusals) {
        EXPECT_EQ(refusal.kind, "missing-capability") << refusal.reason;
        std::string what = refusal.reason;
        for (const char* known : {"arrangement", "accent levels", "pulse"}) {
            if (refusal.reason.find(known) != std::string::npos) {
                what = known;
                break;
            }
        }
        // A passage of an arrangement can need something else as well. The arrangement
        // is reason enough.
        if (!item.lanes.is_null() || refusal.lane.empty())
            found.push_back(refusal.lane + ": " + what);
    }
    std::sort(found.begin(), found.end());
    return found;
}

// Counts what became of the cases, checking each.
struct Outcomes {
    std::set<std::string> rendered;
    int refused = 0;
};

Outcomes performAll(const std::vector<Case>& cases) {
    Outcomes outcomes;
    for (const auto& item : cases) {
        SCOPED_TRACE(item.name);
        const auto result = poly::loadGrooveSpec(item.document);
        const auto wanted = wantedRefusals(item);
        if (const auto* refusals = std::get_if<std::vector<poly::SpecRefusal>>(&result)) {
            ++outcomes.refused;
            EXPECT_EQ(refusalsFound(item, *refusals), wanted);
            EXPECT_FALSE(wanted.empty());
            continue;
        }
        EXPECT_EQ(wanted, std::vector<std::string>{});
        if (!item.lanes.is_null())
            EXPECT_EQ(firstDifference(std::get<poly::LoadedSpec>(result), item.lanes, accentLevels(item.document)), "");
        outcomes.rendered.insert(item.name);
    }
    return outcomes;
}

poly::LoadedSpec loadedCase(const std::string& name) {
    for (const auto& item : performingCases()) {
        if (item.name != name)
            continue;
        auto result = poly::loadGrooveSpec(item.document);
        if (auto* spec = std::get_if<poly::LoadedSpec>(&result))
            return std::move(*spec);
    }
    ADD_FAILURE() << name << " did not load";
    return {};
}

Json expectedOf(const std::string& name) {
    for (const auto& item : performingCases())
        if (item.name == name)
            return item.lanes;
    ADD_FAILURE() << "no case is named " << name;
    return {};
}

} // namespace

// Every case that expects a performance is rendered exactly, or refused for just what
// Poly does not declare: a pulse, more than four accent levels, or an arrangement. Both are
// counted, so moving the pin to a version with other cases fails here until someone has
// looked at them.
TEST(GrooveSpecConformance, EveryPerformingCaseRendersOrIsRefusedForWhatPolyLacks) {
    const auto outcomes = performAll(performingCases());
    EXPECT_EQ(outcomes.rendered.size(), 84u);
    EXPECT_EQ(outcomes.refused, 39);
    EXPECT_EQ(outcomes.rendered.count("psappha"), 1u);
}

TEST(GrooveSpecConformance, EveryReadmeDocumentRendersOrIsRefusedForWhatPolyLacks) {
    const auto outcomes = performAll(readmeCases());
    EXPECT_EQ(outcomes.rendered.size(), 7u);
    EXPECT_EQ(outcomes.refused, 2);
}

// The comparison above is worth nothing if it cannot fail. Each of these changes one
// thing in a groove that matches its case, and the comparison must say so.
TEST(GrooveSpecConformance, NoticesOneAlteredHit) {
    const auto lanes = expectedOf("psappha");
    auto spec = loadedCase("psappha");
    ASSERT_EQ(firstDifference(spec, lanes), "");
    auto& pattern = spec.groove.lanes[0].fixedPattern;
    const auto hit = std::find(pattern.begin(), pattern.end(), true);
    ASSERT_NE(hit, pattern.end());
    *hit = false;
    EXPECT_NE(firstDifference(spec, lanes), "");
}

TEST(GrooveSpecConformance, NoticesOneAlteredAccent) {
    const auto lanes = expectedOf("accent-period-differs");
    auto spec = loadedCase("accent-period-differs");
    ASSERT_EQ(firstDifference(spec, lanes), "");
    auto& accents = spec.groove.lanes[0].accents.steps;
    const auto accent = std::find(accents.begin(), accents.end(), 1.0f);
    ASSERT_NE(accent, accents.end());
    *accent = 0.0f;
    EXPECT_NE(firstDifference(spec, lanes), "");
}

TEST(GrooveSpecConformance, NoticesTwoSwappedLevels) {
    const auto lanes = expectedOf("accent-levels");
    auto spec = loadedCase("accent-levels");
    ASSERT_EQ(firstDifference(spec, lanes, 2), "");
    for (auto& lane : spec.groove.lanes)
        for (float& accent : lane.accents.steps)
            accent = accent == 1.0f ? 0.5f : accent == 0.5f ? 1.0f : accent;
    EXPECT_NE(firstDifference(spec, lanes, 2), "");
}

TEST(GrooveSpecConformance, NoticesOneAlteredPulse) {
    const auto lanes = expectedOf("accent-period-differs");
    auto spec = loadedCase("accent-period-differs");
    ASSERT_EQ(firstDifference(spec, lanes), "");
    spec.groove.lanes[1].cycle.subdivision = 8;
    EXPECT_NE(firstDifference(spec, lanes), "");
}
