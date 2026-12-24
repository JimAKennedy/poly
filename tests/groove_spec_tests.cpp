// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2024-2026 Jim Kennedy

// groove-spec M001. Poly plays groove-spec documents: what it declares it can play
// (S02) and how a document becomes a groove (S03). The rendered notes are compared
// with groove-spec's own cases in groove_spec_conformance_tests.cpp.
#include <string_view>
#include <variant>

#include <groovespec/capabilities.h>
#include <groovespec/perform.h>
#include <gtest/gtest.h>

namespace {

constexpr std::string_view kEmptySpec = R"({"schemaVersion":1,"ensemble":{"lanes":{}},"statements":[]})";

} // namespace

// PS03. The pinned library links and runs in every build that has these tests.
TEST(GrooveSpec, LibraryPerformsTheEmptySpec) {
    const auto result = groovespec::perform(kEmptySpec, groovespec::Capabilities{});
    ASSERT_TRUE(std::holds_alternative<groovespec::Performance>(result));
    EXPECT_TRUE(std::get<groovespec::Performance>(result).lanes.empty());
}
