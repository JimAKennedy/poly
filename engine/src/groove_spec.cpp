// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2024-2026 Jim Kennedy
#include "poly/groove_spec.h"

#include <cstddef>
#include <cstdint>

#include <groovespec/capabilities.h>
#include <groovespec/evaluate.h>
#include <groovespec/perform.h>

namespace poly {

namespace {

// An unaccented hit. An accented one is raised by the engine's own accent boost, to
// about 108.
constexpr uint8_t kSpecVelocity = 80;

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
        lane.accents.steps[step] = hits.accented[i] ? 1.0f : 0.0f;
    }
}

} // namespace

// maxLanes and maxPeriod are kMaxLanes and kMaxSteps, and the pulses are the values
// the plug-in's Subdivision parameter takes. tests/groove_spec_tests.cpp fails when
// any of them disagree.
std::string_view grooveSpecCapabilities() {
    return R"({
  "capabilitiesVersion": 1,
  "operators": ["euclid", "residue", "cells", "fixed", "union", "intersect", "complement", "rotate", "ref"],
  "accent": true,
  "maxLanes": 8,
  "maxPeriod": 64,
  "pulses": ["1/1", "1/2", "1/4", "1/8", "1/16"]
})";
}

std::variant<LoadedSpec, std::vector<SpecRefusal>> loadGrooveSpec(std::string_view document) {
    // The declaration is Poly's own text, and the tests read it, so it always reads.
    const auto capabilities =
        std::get<groovespec::Capabilities>(groovespec::readCapabilities(grooveSpecCapabilities()));
    const auto performed = groovespec::perform(document, capabilities);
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
    for (size_t i = 0; i < lanes.size(); ++i) {
        fillLane(loaded.groove.lanes[i], lanes[i]);
        loaded.laneNames[i] = lanes[i].name;
    }
    return loaded;
}

} // namespace poly
