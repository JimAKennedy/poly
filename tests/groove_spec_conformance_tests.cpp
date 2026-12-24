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
    Json lanes; // what the case expects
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
        if (!file.at("expect").contains("lanes"))
            continue;
        // A case written as raw text or bytes tests the reader; none of those perform.
        // If one ever does, at() throws here and the test fails rather than skips it.
        cases.push_back(
            {file.at("case").get<std::string>(), file.at("document").dump(), file.at("expect").at("lanes")});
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
        cases.push_back(
            {name, blockAfter(line), Json::parse(blockAfter("<!-- case: " + name + " expect -->")).at("lanes")});
    }
    return cases;
}

struct ExpectedLane {
    int64_t numerator = 0;
    int64_t denominator = 0;
    int64_t period = 0;
    std::vector<int64_t> onsets;
    std::set<int64_t> accented;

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
    const auto accented = lane.at("accented").get<std::vector<int64_t>>();
    expected.accented = {accented.begin(), accented.end()};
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

// Renders the groove and returns the first way it differs from the case, or "" when
// it does not. It reads notes only, never the pattern the loader stored.
std::string firstDifference(const poly::LoadedSpec& spec, const Json& lanes) {
    double quarters = 1.0;
    for (const auto& [name, lane] : lanes.items())
        quarters = std::max(quarters, kPeriodsRendered * expectedLane(lane).cycleQuarters());
    const auto rendered = render(spec.groove, quarters);

    size_t matched = 0;
    for (const auto& [name, lane] : lanes.items()) {
        const auto found = std::find(spec.laneNames.begin(), spec.laneNames.end(), name);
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
            // The two velocities the loader promises: 80, and 108 when accented.
            const long velocity = std::lround(notes[i].velocity * 127.0f);
            const long wanted = expected.accented.count(onset) == 1 ? 108 : 80;
            if (velocity != wanted)
                return "lane " + name + " pulse " + std::to_string(onset) + " has velocity " +
                       std::to_string(velocity) + ", not " + std::to_string(wanted);
        }
    }
    for (size_t i = 0; i < rendered.size(); ++i)
        if (!rendered[i].empty() && !lanes.contains(spec.laneNames[i]))
            return "lane " + std::to_string(i) + " sounds and the case does not name it";
    return matched == lanes.size() ? "" : "a lane was not compared";
}

// The lanes of a case whose pulse Poly does not declare, in the order written.
std::vector<std::string> lanesWithOtherPulses(const Json& lanes) {
    std::vector<std::string> names;
    for (const auto& [name, lane] : lanes.items())
        if (!expectedLane(lane).pulseIsDeclared())
            names.push_back(name);
    return names;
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

// Every case that expects a performance is rendered exactly, or refused because of a
// pulse Poly does not declare. Both are counted, so moving the pin to a version with
// other cases fails here until someone has looked at them.
TEST(GrooveSpecConformance, EveryPerformingCaseRendersOrIsRefusedForItsPulse) {
    std::set<std::string> renderedCases;
    int refusedCases = 0;
    for (const auto& item : performingCases()) {
        SCOPED_TRACE(item.name);
        const auto result = poly::loadGrooveSpec(item.document);
        const auto otherPulses = lanesWithOtherPulses(item.lanes);
        if (const auto* refusals = std::get_if<std::vector<poly::SpecRefusal>>(&result)) {
            ++refusedCases;
            std::vector<std::string> refusedLanes;
            for (const auto& refusal : *refusals) {
                EXPECT_EQ(refusal.kind, "missing-capability") << refusal.reason;
                refusedLanes.push_back(refusal.lane);
            }
            // One refusal for each such lane and none for any other reason.
            std::vector<std::string> wanted = otherPulses;
            std::sort(refusedLanes.begin(), refusedLanes.end());
            std::sort(wanted.begin(), wanted.end());
            EXPECT_EQ(refusedLanes, wanted);
            EXPECT_FALSE(wanted.empty());
            continue;
        }
        EXPECT_TRUE(otherPulses.empty());
        EXPECT_EQ(firstDifference(std::get<poly::LoadedSpec>(result), item.lanes), "");
        renderedCases.insert(item.name);
    }
    EXPECT_EQ(renderedCases.size(), 33u);
    EXPECT_EQ(refusedCases, 4);
    EXPECT_EQ(renderedCases.count("psappha"), 1u);
}

TEST(GrooveSpecConformance, EveryReadmeDocumentRenders) {
    const auto cases = readmeCases();
    EXPECT_EQ(cases.size(), 4u);
    for (const auto& item : cases) {
        SCOPED_TRACE(item.name);
        const auto result = poly::loadGrooveSpec(item.document);
        ASSERT_TRUE(std::holds_alternative<poly::LoadedSpec>(result));
        EXPECT_EQ(firstDifference(std::get<poly::LoadedSpec>(result), item.lanes), "");
    }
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

TEST(GrooveSpecConformance, NoticesOneAlteredPulse) {
    const auto lanes = expectedOf("accent-period-differs");
    auto spec = loadedCase("accent-period-differs");
    ASSERT_EQ(firstDifference(spec, lanes), "");
    spec.groove.lanes[1].cycle.subdivision = 8;
    EXPECT_NE(firstDifference(spec, lanes), "");
}
