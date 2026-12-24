// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2024-2026 Jim Kennedy
#include "poly/groove_spec.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include <groovespec/capabilities.h>
#include <groovespec/document.h>
#include <groovespec/evaluate.h>
#include <groovespec/perform.h>

#include "poly/lane_name.h"

namespace poly {

namespace {

// The velocity of a plain hit, and of each accent level, strongest first. They are what a
// person can tell apart by ear, so no step is smaller than the one below it.
constexpr uint8_t kSpecVelocity = 64;
constexpr std::array<uint8_t, 4> kSpecAccentVelocities = {110, 90, 80, 72};

// The strength that raises a plain hit to this velocity. It undoes computeStepVelocity().
constexpr float accentStrength(uint8_t velocity) {
    return static_cast<float>(velocity - kSpecVelocity) /
           (kAccentVelocityBoost * static_cast<float>(127 - kSpecVelocity));
}
static_assert(accentStrength(kSpecAccentVelocities[0]) <= kMaxAccent);

SpecRefusal copyRefusal(const groovespec::Refusal& refusal) {
    SpecRefusal copy;
    copy.kind = refusal.kind;
    copy.reason = refusal.reason;
    copy.lane = refusal.lane;
    copy.pointer = refusal.pointer.value_or("");
    copy.hasPointer = refusal.pointer.has_value();
    copy.line = static_cast<int64_t>(refusal.line);
    copy.column = static_cast<int64_t>(refusal.column);
    return copy;
}

// How much groove-spec may work out for a document. It evaluates every lane of every
// passage before it checks what Poly declares, in up to about 6 bytes for each pulse, and
// the browser's engine has 16 MB. Eight lanes at the default limit fit; many more do not.
constexpr int64_t kMaxWorkForMany = int64_t{1} << 20;

groovespec::Limits workLimits(const groovespec::Document& document) {
    groovespec::Limits limits;
    if (!document.arrangement.empty() || document.lanes.size() > static_cast<size_t>(kMaxLanes))
        limits.maxWork = kMaxWorkForMany;
    return limits;
}

// The same for a document's text. One that does not read is never evaluated, so it needs
// no limit.
groovespec::Limits workLimits(std::string_view text) {
    const auto read = groovespec::read(text);
    const auto* document = std::get_if<groovespec::Document>(&read);
    return document ? workLimits(*document) : groovespec::Limits{};
}

// One note for each drum name in lane_name.cpp. The names themselves stay there.
constexpr std::array<int16_t, 19> kNamedNotes = {36, 37, 38, 39, 42, 45, 46, 49, 56, 60,
                                                 63, 65, 67, 70, 73, 75, 76, 78, 81};

// For lanes whose names say nothing, in the order the Init preset uses. There is one
// for every lane, so a free one is always left.
constexpr std::array<int16_t, kMaxLanes> kOtherNotes = {36, 38, 42, 45, 46, 39, 43, 50};

// "Hi-Hat", "hi_hat" and "hihat" are one name to a person. Documents cannot put a
// space in a name, but laneName() does.
std::string plainName(std::string_view name) {
    std::string plain;
    for (const char c : name) {
        if (c == ' ' || c == '-' || c == '_')
            continue;
        plain.push_back(c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c);
    }
    return plain;
}

// The note of the drum this name names, or -1.
int16_t namedNote(std::string_view name) {
    const std::string plain = plainName(name);
    for (const int16_t note : kNamedNotes)
        if (plain == plainName(noteLabel(note)) || plain == plainName(laneName(note)))
            return note;
    return -1;
}

// Gives every lane a different note. Lanes named after a drum come first, so an
// unknown name written earlier cannot take a drum's note. When two lanes name one
// drum, the first keeps it.
void assignNotes(GrooveState& groove, const std::vector<groovespec::PerformedLane>& lanes) {
    std::array<bool, 128> used{};
    std::vector<size_t> unnamed;
    const auto give = [&groove, &used](size_t lane, int16_t note) {
        groove.lanes[lane].midiNote = note;
        used[static_cast<size_t>(note)] = true;
    };
    for (size_t i = 0; i < lanes.size(); ++i) {
        const int16_t note = namedNote(lanes[i].name);
        if (note >= 0 && !used[static_cast<size_t>(note)])
            give(i, note);
        else
            unnamed.push_back(i);
    }
    size_t next = 0;
    for (const size_t lane : unnamed) {
        while (used[static_cast<size_t>(kOtherNotes[next])])
            ++next;
        give(lane, kOtherNotes[next]);
    }
}

// What the plug-in shows of a lane's name.
constexpr size_t kLaneNameLength = 15;

// Copies the lanes' names, shortening those too long to show. Names that fit are
// placed first, so a shortened one can never take the name another lane really has.
// groove-spec allows only ASCII in a name, so a cut cannot split a character, and no
// '~', so a numbered name cannot repeat a written one.
void assignNames(LoadedSpec& loaded, const std::vector<groovespec::PerformedLane>& lanes) {
    auto& names = loaded.laneNames;
    for (size_t i = 0; i < lanes.size(); ++i)
        if (lanes[i].name.size() <= kLaneNameLength)
            names[i] = lanes[i].name;
    for (size_t i = 0; i < lanes.size(); ++i) {
        const std::string& written = lanes[i].name;
        if (written.size() <= kLaneNameLength)
            continue;
        std::string shown = written.substr(0, kLaneNameLength);
        for (int n = 2; std::find(names.begin(), names.end(), shown) != names.end(); ++n) {
            const std::string mark = "~" + std::to_string(n);
            shown = written.substr(0, kLaneNameLength - mark.size()) + mark;
        }
        names[i] = shown;
        loaded.notices.push_back("Lane \"" + written + "\" is shown as \"" + shown + "\", because names are cut to " +
                                 std::to_string(kLaneNameLength) + " characters.");
    }
}

// Fills a lane that holds its defaults. The two values set to 0 are the only
// defaults that vary a timeline lane's hits.
void fillLane(LaneConfig& lane, const groovespec::PerformedLane& performed) {
    const auto hits = groovespec::reduce(performed.hits);
    lane.timeline = true;
    lane.cycle.steps = static_cast<int>(hits.onsets.period);
    lane.cycle.subdivision = static_cast<int>(performed.pulse.den);
    lane.fixedPatternLength = lane.cycle.steps;
    lane.hitCount = static_cast<int>(hits.onsets.pulses.size()); // for the editor's display
    lane.baseVelocity = kSpecVelocity;
    lane.emphasisProb = 0.0f;
    lane.velocitySpread = 0.0f;
    for (size_t i = 0; i < hits.onsets.pulses.size(); ++i) {
        const auto step = static_cast<size_t>(hits.onsets.pulses[i]);
        lane.fixedPattern[step] = true;
        // Poly declares as many levels as there are velocities, so a level has one.
        if (hits.levels[i] != 0)
            lane.accents.steps[step] = accentStrength(kSpecAccentVelocities[static_cast<size_t>(hits.levels[i] - 1)]);
    }
}

} // namespace

// maxLanes and maxPeriod are kMaxLanes and kMaxSteps, and the pulses are the values
// the plug-in's Subdivision parameter takes. tests/groove_spec_tests.cpp fails when
// any of them disagree.
std::string_view grooveSpecCapabilities() {
    return R"({
  "capabilitiesVersion": 2,
  "operators": ["euclid", "residue", "cells", "fixed", "union", "intersect", "complement", "rotate", "ref"],
  "accent": true,
  "accentLevels": 4,
  "arrangement": false,
  "maxLanes": 8,
  "maxPeriod": 64,
  "pulses": ["1/1", "1/2", "1/4", "1/8", "1/16"]
})";
}

std::variant<LoadedSpec, std::vector<SpecRefusal>> loadGrooveSpec(std::string_view document) {
    if (document.size() > kMaxSpecBytes) {
        SpecRefusal refusal;
        refusal.kind = "too-large";
        refusal.reason = "the file is larger than " + std::to_string(kMaxSpecBytes / 1024) + " KB, the most Poly reads";
        return std::vector<SpecRefusal>{std::move(refusal)};
    }
    // The declaration is Poly's own text, and the tests read it, so it always reads.
    const auto capabilities =
        std::get<groovespec::Capabilities>(groovespec::readCapabilities(grooveSpecCapabilities()));
    const auto performed = groovespec::perform(document, capabilities, workLimits(document));
    if (const auto* refused = std::get_if<std::vector<groovespec::Refusal>>(&performed)) {
        std::vector<SpecRefusal> refusals;
        refusals.reserve(refused->size());
        for (const auto& refusal : *refused)
            refusals.push_back(copyRefusal(refusal));
        return refusals;
    }

    // The check above has held the lane count to kMaxLanes, and every reduced period
    // to kMaxSteps, so what follows cannot run past an array.
    const auto& lanes = std::get<groovespec::Performance>(performed).lanes;
    LoadedSpec loaded;
    for (size_t i = 0; i < loaded.groove.lanes.size(); ++i)
        loaded.groove.lanes[i].id = static_cast<int>(i);
    loaded.groove.activeLaneCount = static_cast<int>(lanes.size());
    if (lanes.empty()) {
        // Every surface expects a lane to show, so silence is one lane, switched off.
        loaded.groove.activeLaneCount = 1;
        loaded.groove.lanes[0].active = false;
        return loaded;
    }
    for (size_t i = 0; i < lanes.size(); ++i)
        fillLane(loaded.groove.lanes[i], lanes[i]);
    assignNames(loaded, lanes);
    assignNotes(loaded.groove, lanes);
    return loaded;
}

SpecOutcome loadGrooveSpecIntoScene(SceneState& scenes, SpecUndo& undo, std::string_view document) {
    SpecOutcome outcome;
    if (scenes.select == SceneSelect::Morph) {
        SpecRefusal refusal;
        refusal.kind = "no-single-scene";
        refusal.reason = "Morph blends scenes A and B, and a spec replaces one of them. Choose scene A or B first";
        outcome.refusals.push_back(std::move(refusal));
        return outcome;
    }
    auto result = loadGrooveSpec(document);
    if (auto* refusals = std::get_if<std::vector<SpecRefusal>>(&result)) {
        outcome.refusals = std::move(*refusals);
        return outcome;
    }
    auto& loaded = std::get<LoadedSpec>(result);
    const bool isB = scenes.select == SceneSelect::B;
    GrooveState& scene = isB ? scenes.sceneB : scenes.sceneA;
    undo.scene = isB ? 1 : 0;
    undo.groove = scene;
    scene = loaded.groove;
    outcome.laneNames = std::move(loaded.laneNames);
    outcome.notices = std::move(loaded.notices);
    return outcome;
}

bool undoGrooveSpec(SceneState& scenes, SpecUndo& undo) {
    if (undo.scene < 0)
        return false;
    (undo.scene == 1 ? scenes.sceneB : scenes.sceneA) = undo.groove;
    undo.scene = -1;
    return true;
}

} // namespace poly
