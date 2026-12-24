// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2024-2026 Jim Kennedy

// groove-spec M001. Poly plays groove-spec documents: what it declares it can play
// (S02) and how a document becomes a groove (S03). The rendered notes are compared
// with groove-spec's own cases in groove_spec_conformance_tests.cpp.
#include <algorithm>
#include <cstdint>
#include <set>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include <groovespec/capabilities.h>
#include <groovespec/perform.h>
#include <gtest/gtest.h>

#include "poly/groove_spec.h"
#include "poly/params_def.h"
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
