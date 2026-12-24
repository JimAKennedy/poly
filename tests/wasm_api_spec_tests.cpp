// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2024-2026 Jim Kennedy

// groove-spec M002/S01. Loading a spec replaces one scene and keeps a way back. The
// rules live in loadGrooveSpecIntoScene and undoGrooveSpec, where whole scenes can be
// compared by the bytes they save; the WebAssembly entry points are checked through
// what the page can read from them.
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include <gtest/gtest.h>

#include "poly/engine.h"
#include "poly/groove_spec.h"
#include "poly/presets.h"
#include "poly/scene.h"
#include "poly/state_io.h"
#include "poly/types.h"
#include "poly/wasm_api.h"

namespace {

// The final document of groove-spec's README.
const std::string kReadme = R"({"schemaVersion": 1,
 "ensemble": {"lanes": {"kick": {"pulse": "1/16"}, "snare": {"pulse": "1/16"}, "hat": {"pulse": "1/16"}}},
 "patterns": {"four": {"euclid": [4, 16]}, "backbeat": {"fixed": [4, 12], "steps": 16}},
 "statements": [
   {"play": {"lane": "kick", "pattern": {"ref": "four"}, "accent": {"residue": [16, [0]]}}},
   {"play": {"lane": "snare", "pattern": {"ref": "backbeat"}}},
   {"play": {"lane": "hat", "pattern": {"complement": {"union": [{"ref": "four"}, {"ref": "backbeat"}]}},
             "accent": {"residue": [4, [2]]}}}]})";

// One lane named "a" playing this pattern, beside these named patterns.
std::string plays(const std::string& pattern, const std::string& patterns = "", const std::string& pulse = "1/16") {
    return R"({"schemaVersion":1,"ensemble":{"lanes":{"a":{"pulse":")" + pulse + R"("}}},"patterns":{)" + patterns +
           R"(},"statements":[{"play":{"lane":"a","pattern":)" + pattern + "}}]}";
}

// Dense patterns that each turn the one before by a pulse: 256 of them pass
// groove-spec's work limit.
std::string chainOf(int names) {
    std::string patterns = R"("n0":{"euclid":[65535,65536]})";
    for (int i = 1; i < names; ++i)
        patterns += ",\"n" + std::to_string(i) + R"(":{"rotate":[{"ref":"n)" + std::to_string(i - 1) + R"("},1]})";
    return plays(R"({"ref":"n)" + std::to_string(names - 1) + R"("})", patterns);
}

// One document for every kind of refusal.
std::vector<std::pair<std::string, std::string>> refusedDocuments() {
    return {
        {"malformed", "{"},
        {"unsupported", R"({"schemaVersion":3,"ensemble":{"lanes":{}},"statements":[]})"},
        {"invalid-argument", plays(R"({"euclid":[9,8]})")},
        {"unknown-name", plays(R"({"ref":"nobody"})")},
        {"circular-name", plays(R"({"ref":"x"})", R"("x":{"ref":"y"},"y":{"ref":"x"})")},
        {"missing-capability", plays(R"({"euclid":[3,8]})", "", "1/12")},
        {"period-too-long", plays(R"({"union":[{"residue":[65536,[0]]},{"residue":[65535,[0]]}]})")},
        {"too-much-work", chainOf(400)},
        {"too-large", kReadme + std::string(poly::kMaxSpecBytes, ' ')},
    };
}

std::vector<uint8_t> saved(const poly::SceneState& scenes) {
    std::vector<uint8_t> bytes;
    EXPECT_TRUE(poly::writeSceneState(
        [&bytes](const void* data, std::size_t size) {
            const auto* from = static_cast<const uint8_t*>(data);
            bytes.insert(bytes.end(), from, from + size);
            return true;
        },
        scenes));
    return bytes;
}

std::vector<uint8_t> saved(const poly::GrooveState& groove) {
    std::vector<uint8_t> bytes;
    EXPECT_TRUE(poly::writeGrooveStateBody(
        [&bytes](const void* data, std::size_t size) {
            const auto* from = static_cast<const uint8_t*>(data);
            bytes.insert(bytes.end(), from, from + size);
            return true;
        },
        groove));
    return bytes;
}

// Two different busy scenes with a chain over them.
poly::SceneState busyScenes() {
    poly::SceneState scenes;
    scenes.sceneA = poly::makeFactoryPreset(9);
    scenes.sceneB = poly::makeFactoryPreset(20);
    auto& lane = scenes.sceneA.lanes[1];
    lane.probability = 0.37f;
    lane.microTimingMs[3] = 7.5f;
    lane.accents.steps[2] = 0.6f;
    lane.mutationRate = 0.2f;
    lane.phraseLength = 3.5f;
    lane.laneSeed = 77;
    lane.seedLocked = true;
    scenes.sceneA.seed = 4242;
    scenes.sceneA.macros.tension = 0.8f;
    scenes.morphAmount = 0.25f;
    scenes.noteMap.map[36] = 40;
    scenes.chain.enabled = true;
    scenes.chain.entryCount = 2;
    scenes.chain.entries[1].scene = poly::SceneSelect::B;
    scenes.chain.entries[1].bars = 3;
    return scenes;
}

int load(PolyContext ctx, const std::string& document) {
    return poly_load_spec(ctx, reinterpret_cast<const uint8_t*>(document.data()), static_cast<int>(document.size()));
}

// Each note of the first `quarters` quarter notes, played by a fresh copy.
std::vector<double> played(PolyContext source, int quarters = 16) {
    PolyContext ctx = poly_create();
    poly_copy_scenes(ctx, source);
    std::vector<double> notes;
    for (int q = 0; q < quarters; ++q) {
        const int count = poly_render(ctx, q, q + 1, 120.0, 44100.0, 512, 1, 0, 0.0, 0.0, q == 0 ? 1 : 0);
        const double* events = poly_event_buffer(ctx);
        notes.insert(notes.end(), events, events + static_cast<std::ptrdiff_t>(count) * 6);
    }
    poly_destroy(ctx);
    return notes;
}

} // namespace

// PS18. The whole groove comes back, by the bytes a project would save.
TEST(WasmSpec, GoesBackToAnEditedGroove) {
    auto scenes = busyScenes();
    const auto before = saved(scenes);
    poly::SpecUndo undo;
    ASSERT_TRUE(poly::loadGrooveSpecIntoScene(scenes, undo, kReadme).refusals.empty());
    EXPECT_NE(saved(scenes), before);
    EXPECT_EQ(undo.scene, 0);

    scenes.sceneA.lanes[0].fixedPattern[3] = true; // an edit after loading is discarded
    EXPECT_TRUE(poly::undoGrooveSpec(scenes, undo));
    EXPECT_EQ(saved(scenes), before);

    EXPECT_FALSE(poly::undoGrooveSpec(scenes, undo)) << "there is one step back, not two";
    EXPECT_EQ(saved(scenes), before);
}

TEST(WasmSpec, GoesBackInTheSceneItLoaded) {
    auto scenes = busyScenes();
    const auto before = saved(scenes);
    poly::SpecUndo undo;
    ASSERT_TRUE(poly::loadGrooveSpecIntoScene(scenes, undo, kReadme).refusals.empty());
    scenes.select = poly::SceneSelect::B;
    EXPECT_TRUE(poly::undoGrooveSpec(scenes, undo));
    scenes.select = poly::SceneSelect::A;
    EXPECT_EQ(saved(scenes), before);
}

// PS19
TEST(WasmSpec, LoadingTouchesOneScene) {
    for (const bool intoB : {false, true}) {
        SCOPED_TRACE(intoB ? "into B" : "into A");
        auto scenes = busyScenes();
        scenes.select = intoB ? poly::SceneSelect::B : poly::SceneSelect::A;
        const auto before = saved(scenes);
        auto expected = scenes;
        (intoB ? expected.sceneB : expected.sceneA) = std::get<poly::LoadedSpec>(poly::loadGrooveSpec(kReadme)).groove;
        poly::SpecUndo undo;
        ASSERT_TRUE(poly::loadGrooveSpecIntoScene(scenes, undo, kReadme).refusals.empty());
        EXPECT_EQ(undo.scene, intoB ? 1 : 0);
        EXPECT_EQ(saved(scenes), saved(expected));
        EXPECT_TRUE(poly::undoGrooveSpec(scenes, undo));
        EXPECT_EQ(saved(scenes), before);
    }
}

// PS20
TEST(WasmSpec, EachRefusalKindChangesNothing) {
    auto scenes = busyScenes();
    const auto original = saved(scenes);
    poly::SpecUndo undo;
    ASSERT_TRUE(poly::loadGrooveSpecIntoScene(scenes, undo, kReadme).refusals.empty());
    const auto before = saved(scenes);
    const auto wayBack = saved(undo.groove);
    for (const auto& [kind, document] : refusedDocuments()) {
        SCOPED_TRACE(kind);
        const auto outcome = poly::loadGrooveSpecIntoScene(scenes, undo, document);
        ASSERT_FALSE(outcome.refusals.empty());
        EXPECT_EQ(outcome.refusals[0].kind, kind);
        EXPECT_FALSE(outcome.refusals[0].reason.empty());
        EXPECT_EQ(saved(scenes), before);
        EXPECT_EQ(undo.scene, 0);
        EXPECT_EQ(saved(undo.groove), wayBack);
    }
    EXPECT_TRUE(poly::undoGrooveSpec(scenes, undo));
    EXPECT_EQ(saved(scenes), original);
}

TEST(WasmSpec, RefusesWhileMorphIsSelected) {
    auto scenes = busyScenes();
    scenes.select = poly::SceneSelect::Morph;
    const auto before = saved(scenes);
    poly::SpecUndo undo;
    const auto outcome = poly::loadGrooveSpecIntoScene(scenes, undo, kReadme);
    ASSERT_EQ(outcome.refusals.size(), 1u);
    EXPECT_EQ(outcome.refusals[0].kind, "no-single-scene");
    EXPECT_NE(outcome.refusals[0].reason.find("Choose scene A or B"), std::string::npos);
    EXPECT_EQ(saved(scenes), before);
    EXPECT_EQ(undo.scene, -1);
}

TEST(WasmSpec, LoadsAGrooveWithItsNamesAndNotices) {
    PolyContext ctx = poly_create();
    ASSERT_EQ(load(ctx, kReadme), 1);
    EXPECT_EQ(poly_active_lane_count(ctx), 3);
    EXPECT_STREQ(poly_spec_lane_name(ctx, 0), "kick");
    EXPECT_STREQ(poly_spec_lane_name(ctx, 1), "snare");
    EXPECT_STREQ(poly_spec_lane_name(ctx, 2), "hat");
    EXPECT_STREQ(poly_spec_lane_name(ctx, 3), "");
    EXPECT_STREQ(poly_spec_lane_name(ctx, -1), "");
    EXPECT_STREQ(poly_spec_lane_name(ctx, 8), "");
    EXPECT_EQ(poly_spec_notice_count(ctx), 0);
    EXPECT_EQ(poly_spec_refusal_count(ctx), 0);
    EXPECT_EQ(poly_spec_max_bytes(), static_cast<int>(poly::kMaxSpecBytes));

    ASSERT_EQ(load(ctx, R"({"schemaVersion":1,"ensemble":{"lanes":{"a-very-long-name":{"pulse":"1/8"}}},
                            "statements":[{"play":{"lane":"a-very-long-name","pattern":{"euclid":[3,8]}}}]})"),
              1);
    ASSERT_EQ(poly_spec_notice_count(ctx), 1);
    EXPECT_NE(std::string(poly_spec_notice(ctx, 0)).find("a-very-long-name"), std::string::npos);
    EXPECT_STREQ(poly_spec_notice(ctx, 1), "");
    poly_destroy(ctx);
}

TEST(WasmSpec, ReportsEveryRefusalWithItsPlace) {
    PolyContext ctx = poly_create();
    ASSERT_EQ(load(ctx, "{"), 0);
    ASSERT_EQ(poly_spec_refusal_count(ctx), 1);
    EXPECT_STREQ(poly_spec_refusal_kind(ctx, 0), "malformed");
    EXPECT_EQ(poly_spec_refusal_line(ctx, 0), 1);
    EXPECT_EQ(poly_spec_refusal_column(ctx, 0), 2);

    ASSERT_EQ(load(ctx, plays(R"({"union":[{"residue":[7,[0]]},{"residue":[11,[0]]}]})")), 0);
    ASSERT_EQ(poly_spec_refusal_count(ctx), 1);
    EXPECT_STREQ(poly_spec_refusal_lane(ctx, 0), "a");
    EXPECT_NE(std::string(poly_spec_refusal_reason(ctx, 0)).find("77"), std::string::npos);
    EXPECT_STREQ(poly_spec_refusal_reason(ctx, 1), "");
    EXPECT_EQ(poly_spec_refusal_line(ctx, -1), 0);
    EXPECT_STREQ(poly_spec_lane_name(ctx, 0), "");

    ASSERT_EQ(poly_load_spec(ctx, nullptr, 0), 0);
    EXPECT_STREQ(poly_spec_refusal_kind(ctx, 0), "malformed");
    poly_destroy(ctx);
}

TEST(WasmSpec, ARefusedDocumentPlaysOnAndGoingBackPlaysAsBefore) {
    PolyContext ctx = poly_create();
    poly_load_preset(ctx, 9);
    const auto before = played(ctx);
    ASSERT_FALSE(before.empty());
    for (const auto& [kind, document] : refusedDocuments()) {
        SCOPED_TRACE(kind);
        EXPECT_EQ(load(ctx, document), 0);
        EXPECT_STREQ(poly_spec_refusal_kind(ctx, 0), kind.c_str());
        EXPECT_EQ(poly_spec_undo_scene(ctx), -1);
        EXPECT_EQ(played(ctx), before);
    }
    ASSERT_EQ(load(ctx, kReadme), 1);
    EXPECT_NE(played(ctx), before);
    EXPECT_EQ(poly_spec_undo_scene(ctx), 0);
    EXPECT_EQ(poly_undo_spec(ctx), 1);
    EXPECT_EQ(played(ctx), before);
    EXPECT_EQ(poly_spec_undo_scene(ctx), -1);
    EXPECT_EQ(poly_undo_spec(ctx), 0);
    poly_destroy(ctx);
}

TEST(WasmSpec, APresetInThatSceneEndsTheWayBack) {
    PolyContext ctx = poly_create();
    ASSERT_EQ(load(ctx, kReadme), 1);
    poly_action_apply_preset_to_scene(ctx, 9, 1);
    EXPECT_EQ(poly_spec_undo_scene(ctx), 0) << "a preset in the other scene ended it";
    poly_action_apply_preset_to_scene(ctx, 9, 0);
    EXPECT_EQ(poly_spec_undo_scene(ctx), -1);

    ASSERT_EQ(load(ctx, kReadme), 1);
    poly_load_preset(ctx, 9);
    EXPECT_EQ(poly_spec_undo_scene(ctx), -1);
    poly_destroy(ctx);
}

// The lane a .mid replaced belongs to the groove that is gone.
TEST(WasmSpec, ALoadEndsALaneImportsWayBack) {
    // One bar of eighth notes with hits on 0, 2, 4, 5 and 7.
    std::vector<uint8_t> midi = {'M', 'T',  'h',  'd', 0,   0,   0,   6, 0, 0, 0,
                                 1,   0x01, 0xE0, 'M', 'T', 'r', 'k', 0, 0, 0, 0};
    const auto wait = [&midi](int ticks) {
        if (ticks >= 128)
            midi.push_back(static_cast<uint8_t>(0x80 | (ticks >> 7)));
        midi.push_back(static_cast<uint8_t>(ticks & 0x7F));
    };
    int now = 0;
    for (const int step : {0, 2, 4, 5, 7}) {
        wait(step * 240 - now);
        midi.insert(midi.end(), {0x90, 36, 100});
        wait(120);
        midi.insert(midi.end(), {0x80, 36, 0});
        now = step * 240 + 120;
    }
    wait(1920 - now);
    midi.insert(midi.end(), {0xFF, 0x2F, 0x00});
    midi[21] = static_cast<uint8_t>(midi.size() - 22);

    PolyContext ctx = poly_create();
    ASSERT_EQ(poly_import_midi(ctx, 0, midi.data(), static_cast<int>(midi.size())), 1);
    ASSERT_EQ(load(ctx, kReadme), 1);
    EXPECT_EQ(poly_revert_import(ctx, 0), 0);
    ASSERT_EQ(poly_import_midi(ctx, 0, midi.data(), static_cast<int>(midi.size())), 1);
    ASSERT_EQ(poly_undo_spec(ctx), 1);
    EXPECT_EQ(poly_revert_import(ctx, 0), 0);
    poly_destroy(ctx);
}

TEST(WasmSpec, CopiesOneScene) {
    PolyContext from = poly_create();
    poly_load_preset(from, 9);
    ASSERT_EQ(load(from, kReadme), 1);
    PolyContext to = poly_create();
    poly_action_apply_preset_to_scene(to, 20, 1);
    poly_chain_add_entry(to, 1, 3);
    poly_action_select_scene(to, 1);
    const auto sceneB = played(to);

    poly_copy_scene(to, from, 0);
    EXPECT_EQ(poly_scene_select(to), 1);
    EXPECT_EQ(poly_chain_entry_count(to), 1);
    EXPECT_EQ(played(to), sceneB);
    poly_action_select_scene(to, 0);
    EXPECT_EQ(played(to), played(from));
    poly_copy_scene(to, from, 2); // not a scene: nothing to copy
    EXPECT_EQ(played(to), played(from));
    poly_destroy(from);
    poly_destroy(to);
}

// groove-spec-v2 M002/S01. A piece loads beside the scenes, and says what it says through
// the same functions as a groove.
TEST(WasmSpec, LoadsAPieceAndLeavesTheScenes) {
    PolyContext ctx = poly_create();
    const auto load = [ctx](const std::string& text) {
        return poly_load_piece(ctx, reinterpret_cast<const uint8_t*>(text.data()), static_cast<int>(text.size()));
    };
    const auto lanes = poly_active_lane_count(ctx);
    EXPECT_EQ(load(R"({"schemaVersion":2,"ensemble":{"lanes":{"bell":{"pulse":"1/8"}}},
        "passages":{"A":{"statements":[{"play":{"lane":"bell","pattern":{"euclid":[3,8]}}}]}},
        "arrangement":[{"passage":"A","pulses":16,"of":"bell"}]})"),
              1);
    EXPECT_STREQ(poly_spec_lane_name(ctx, 0), "bell");
    EXPECT_EQ(poly_spec_refusal_count(ctx), 0);
    EXPECT_EQ(poly_active_lane_count(ctx), lanes);
    EXPECT_EQ(poly_spec_undo_scene(ctx), -1);

    EXPECT_EQ(load(kReadme), 0);
    ASSERT_EQ(poly_spec_refusal_count(ctx), 1);
    EXPECT_STREQ(poly_spec_refusal_kind(ctx, 0), "no-arrangement");
    EXPECT_EQ(poly_load_piece(ctx, nullptr, 0), 0);
    poly_destroy(ctx);
}
