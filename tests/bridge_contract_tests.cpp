// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2024-2026 Jim Kennedy
#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <set>
#include <string>
#include <vector>

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include "choc/text/choc_JSON.h"
#include "poly/euclidean.h"
#include "poly/presets.h"
#include "poly/scene.h"
#include "webui/bridge_params.h"
#include "webui/bridge_serialization.h"

using json = nlohmann::json;

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

static json loadFixture(const char* filename) {
    std::string path = std::string(FIXTURE_DIR) + "/" + filename;
    std::ifstream f(path);
    EXPECT_TRUE(f.good()) << "Cannot open fixture: " << path;
    return json::parse(f);
}

static json loadSchema() {
    std::string path = std::string(SCHEMA_DIR) + "/bridge.schema.json";
    std::ifstream f(path);
    EXPECT_TRUE(f.good()) << "Cannot open schema: " << path;
    return json::parse(f);
}

static std::array<std::string, poly::kMaxLanes> kDefaultLaneNames = {"Lane 0", "Lane 1", "Lane 2", "Lane 3",
                                                                     "Lane 4", "Lane 5", "Lane 6", "Lane 7"};

static const std::string& testLaneName(int lane, void* ctx) {
    auto* names = static_cast<std::array<std::string, poly::kMaxLanes>*>(ctx);
    return (*names)[lane];
}

// ---------------------------------------------------------------------------
// T02: ParamId Resolution Tests
// ---------------------------------------------------------------------------

TEST(BridgeContract, EditFixtureParamIdsAllResolve) {
    auto fixture = loadFixture("edits.json");
    for (const auto& msg : fixture["messages"]) {
        std::string paramId = msg["paramId"];
        auto resolved = poly::webui::resolveParamId(paramId.c_str());
        EXPECT_TRUE(resolved.has_value()) << "Unresolved paramId: " << paramId << " (label: " << msg["label"] << ")";
    }
}

TEST(BridgeContract, MacroParamIdsResolve) {
    const char* macros[] = {"macro.complexity", "macro.density", "macro.syncopation",
                            "macro.swing",      "macro.tension", "macro.humanize"};
    for (auto* name : macros) {
        auto id = poly::webui::resolveParamId(name);
        ASSERT_TRUE(id.has_value()) << "macro param not resolved: " << name;
    }
    EXPECT_EQ(*poly::webui::resolveParamId("macro.complexity"), poly::ParamIDs::kMacroComplexity);
    EXPECT_EQ(*poly::webui::resolveParamId("macro.density"), poly::ParamIDs::kMacroDensity);
    EXPECT_EQ(*poly::webui::resolveParamId("macro.syncopation"), poly::ParamIDs::kMacroSyncopation);
    EXPECT_EQ(*poly::webui::resolveParamId("macro.swing"), poly::ParamIDs::kMacroSwing);
    EXPECT_EQ(*poly::webui::resolveParamId("macro.tension"), poly::ParamIDs::kMacroTension);
    EXPECT_EQ(*poly::webui::resolveParamId("macro.humanize"), poly::ParamIDs::kMacroHumanize);
}

TEST(BridgeContract, LaneExprParamIdsResolve) {
    auto vel0 = poly::webui::resolveParamId("lane.0.velocity");
    ASSERT_TRUE(vel0.has_value());
    EXPECT_EQ(*vel0, poly::ParamIDs::laneParam(0, poly::ParamIDs::kBaseVelocity));

    auto prob2 = poly::webui::resolveParamId("lane.2.probability");
    ASSERT_TRUE(prob2.has_value());
    EXPECT_EQ(*prob2, poly::ParamIDs::laneParam(2, poly::ParamIDs::kProbability));

    auto swing7 = poly::webui::resolveParamId("lane.7.swing");
    ASSERT_TRUE(swing7.has_value());
    EXPECT_EQ(*swing7, poly::ParamIDs::laneParam(7, poly::ParamIDs::kSwingAmount));
}

TEST(BridgeContract, LaneCoreParamIdsResolve) {
    auto steps0 = poly::webui::resolveParamId("lane.0.steps");
    ASSERT_TRUE(steps0.has_value());
    EXPECT_EQ(*steps0, poly::ParamIDs::laneCoreParam(0, poly::ParamIDs::kCoreSteps));

    auto note3 = poly::webui::resolveParamId("lane.3.note");
    ASSERT_TRUE(note3.has_value());
    EXPECT_EQ(*note3, poly::ParamIDs::laneCoreParam(3, poly::ParamIDs::kCoreMidiNote));
}

TEST(BridgeContract, SceneParamIdsResolve) {
    EXPECT_EQ(*poly::webui::resolveParamId("scene.morph"), poly::ParamIDs::kSceneMorph);
    EXPECT_EQ(*poly::webui::resolveParamId("scene.select"), poly::ParamIDs::kSceneSelect);
}

TEST(BridgeContract, GlobalParamIdsResolve) {
    EXPECT_EQ(*poly::webui::resolveParamId("activeLaneCount"), poly::ParamIDs::kActiveLaneCount);
    EXPECT_EQ(*poly::webui::resolveParamId("seed"), poly::ParamIDs::kSeed);
}

TEST(BridgeContract, ChainParamIdsResolve) {
    EXPECT_EQ(*poly::webui::resolveParamId("chain.enabled"), poly::ParamIDs::kChainEnabled);
    EXPECT_EQ(*poly::webui::resolveParamId("chain.mode"), poly::ParamIDs::kChainMode);

    auto scene0 = poly::webui::resolveParamId("chain.entry.0.scene");
    ASSERT_TRUE(scene0.has_value());
    EXPECT_EQ(*scene0, poly::ParamIDs::chainEntryParam(0, poly::ParamIDs::kChainEntryScene));

    auto bars1 = poly::webui::resolveParamId("chain.entry.1.bars");
    ASSERT_TRUE(bars1.has_value());
    EXPECT_EQ(*bars1, poly::ParamIDs::chainEntryParam(1, poly::ParamIDs::kChainEntryBars));
}

TEST(BridgeContract, InvalidParamIdsReturnNullopt) {
    EXPECT_FALSE(poly::webui::resolveParamId("nonexistent"));
    EXPECT_FALSE(poly::webui::resolveParamId("macro.nonexistent"));
    EXPECT_FALSE(poly::webui::resolveParamId("lane.0.nonexistent"));
    EXPECT_FALSE(poly::webui::resolveParamId("lane.-1.velocity"));
    EXPECT_FALSE(poly::webui::resolveParamId(""));
}

// ---------------------------------------------------------------------------
// T03: State Serialization Tests
// ---------------------------------------------------------------------------

static json serializeInitPreset() {
    poly::GrooveState gs{};
    gs.activeLaneCount = poly::kMaxLanes;
    static constexpr int kSteps[] = {4, 4, 8, 5, 7, 3, 6, 9};
    static constexpr int kSubs[] = {4, 4, 8, 16, 8, 16, 16, 16};
    static constexpr int kHits[] = {4, 2, 8, 3, 4, 2, 4, 5};
    static constexpr int kNotes[] = {36, 38, 42, 45, 46, 39, 43, 50};
    for (int i = 0; i < poly::kMaxLanes; ++i) {
        gs.lanes[i].id = i;
        gs.lanes[i].cycle = {kSteps[i], kSubs[i]};
        gs.lanes[i].hitCount = kHits[i];
        gs.lanes[i].midiNote = kNotes[i];
        gs.lanes[i].baseVelocity = 100;
        gs.lanes[i].probability = 1.0f;
    }

    poly::SceneState ss{};
    auto names = kDefaultLaneNames;
    std::string jsonStr = poly::grooveStateToJson(gs, ss, testLaneName, &names, "Init");
    return json::parse(jsonStr);
}

TEST(BridgeContract, InitPresetSerializesToValidJson) {
    auto j = serializeInitPreset();
    EXPECT_EQ(j["type"], "state");
    EXPECT_TRUE(j.contains("state"));
}

TEST(BridgeContract, StateHasRequiredTopLevelFields) {
    auto j = serializeInitPreset();
    const auto& s = j["state"];

    EXPECT_TRUE(s.contains("preset"));
    EXPECT_TRUE(s.contains("seed"));
    EXPECT_TRUE(s.contains("scene"));
    EXPECT_TRUE(s.contains("macros"));
    EXPECT_TRUE(s.contains("lanes"));
    EXPECT_TRUE(s.contains("presets"));
    EXPECT_TRUE(s.contains("chain"));
    EXPECT_TRUE(s.contains("noteMap"));

    EXPECT_TRUE(s["preset"].is_string());
    EXPECT_TRUE(s["seed"].is_number_integer());
    EXPECT_TRUE(s["scene"].is_string());
    EXPECT_TRUE(s["macros"].is_object());
    EXPECT_TRUE(s["lanes"].is_array());
    EXPECT_TRUE(s["presets"].is_array());
    EXPECT_TRUE(s["chain"].is_object());
    EXPECT_TRUE(s["noteMap"].is_array());
}

TEST(BridgeContract, StatePresetNameMatches) {
    auto j = serializeInitPreset();
    EXPECT_EQ(j["state"]["preset"], "Init");
}

TEST(BridgeContract, StateLaneCountMatchesActiveLanes) {
    auto j = serializeInitPreset();
    EXPECT_EQ(j["state"]["lanes"].size(), static_cast<size_t>(poly::kMaxLanes));
}

TEST(BridgeContract, StateSceneIsValidEnum) {
    auto j = serializeInitPreset();
    std::string scene = j["state"]["scene"];
    EXPECT_TRUE(scene == "A" || scene == "B" || scene == "Morph") << "Invalid scene: " << scene;
}

TEST(BridgeContract, StateMacrosHaveAllFields) {
    auto j = serializeInitPreset();
    const auto& m = j["state"]["macros"];
    for (auto* key : {"complexity", "density", "syncopation", "swing", "tension", "humanize"}) {
        EXPECT_TRUE(m.contains(key)) << "Missing macro field: " << key;
        EXPECT_TRUE(m[key].is_number()) << "Macro field not a number: " << key;
    }
}

TEST(BridgeContract, StateLaneHasRequiredFields) {
    auto j = serializeInitPreset();
    auto schema = loadSchema();
    auto requiredFields = schema["definitions"]["lane"]["required"];

    for (size_t i = 0; i < j["state"]["lanes"].size(); ++i) {
        const auto& lane = j["state"]["lanes"][i];
        for (const auto& field : requiredFields) {
            std::string key = field;
            EXPECT_TRUE(lane.contains(key)) << "Lane " << i << " missing required field: " << key;
        }
    }
}

TEST(BridgeContract, StateLanePatternLengthMatchesSteps) {
    auto j = serializeInitPreset();
    for (size_t i = 0; i < j["state"]["lanes"].size(); ++i) {
        const auto& lane = j["state"]["lanes"][i];
        int steps = lane["steps"];
        EXPECT_EQ(lane["pattern"].size(), static_cast<size_t>(steps))
            << "Lane " << i << " pattern length mismatch: expected " << steps;
        EXPECT_EQ(lane["mt"].size(), static_cast<size_t>(steps))
            << "Lane " << i << " micro-timing array length mismatch";
        EXPECT_EQ(lane["accents"].size(), static_cast<size_t>(steps))
            << "Lane " << i << " accents array length mismatch";
    }
}

TEST(BridgeContract, StateNoteMapHas128Entries) {
    auto j = serializeInitPreset();
    EXPECT_EQ(j["state"]["noteMap"].size(), 128u);
}

TEST(BridgeContract, StateNoteMapDefaultIsIdentity) {
    auto j = serializeInitPreset();
    for (int i = 0; i < 128; ++i) {
        EXPECT_EQ(j["state"]["noteMap"][i].get<int>(), i) << "NoteMap[" << i << "] should be identity";
    }
}

TEST(BridgeContract, StatePresetsArrayHasFactoryPresets) {
    auto j = serializeInitPreset();
    EXPECT_EQ(j["state"]["presets"].size(), static_cast<size_t>(poly::kFactoryPresetCount));
    for (const auto& p : j["state"]["presets"]) {
        EXPECT_TRUE(p.contains("name"));
        EXPECT_TRUE(p.contains("description"));
        EXPECT_TRUE(p["name"].is_string());
        EXPECT_FALSE(p["name"].get<std::string>().empty());
    }
}

TEST(BridgeContract, StateChainHasRequiredFields) {
    auto j = serializeInitPreset();
    const auto& chain = j["state"]["chain"];
    EXPECT_TRUE(chain.contains("enabled"));
    EXPECT_TRUE(chain.contains("mode"));
    EXPECT_TRUE(chain.contains("entryCount"));
    EXPECT_TRUE(chain.contains("entries"));
    EXPECT_TRUE(chain["enabled"].is_boolean());
    EXPECT_TRUE(chain["entries"].is_array());
}

TEST(BridgeContract, FactoryPresetsSerialization) {
    for (int pi = 0; pi < poly::kFactoryPresetCount; ++pi) {
        auto gs = poly::makeFactoryPreset(pi);
        poly::SceneState ss{};
        auto names = kDefaultLaneNames;
        std::string presetName = poly::getFactoryPresetInfo(pi).name;
        std::string jsonStr = poly::grooveStateToJson(gs, ss, testLaneName, &names, presetName);

        json j;
        ASSERT_NO_THROW(j = json::parse(jsonStr)) << "Invalid JSON for preset " << pi << " (" << presetName << ")";
        EXPECT_EQ(j["type"], "state");
        EXPECT_EQ(j["state"]["preset"], presetName);

        int laneCount = j["state"]["lanes"].size();
        EXPECT_GE(laneCount, 1);
        EXPECT_LE(laneCount, poly::kMaxLanes);

        for (int li = 0; li < laneCount; ++li) {
            const auto& lane = j["state"]["lanes"][li];
            int steps = lane["steps"];
            EXPECT_EQ(lane["pattern"].size(), static_cast<size_t>(steps))
                << "Preset " << presetName << " lane " << li << " pattern/steps mismatch";
        }
    }
}

TEST(BridgeContract, LaneHueIsValidHexColor) {
    auto j = serializeInitPreset();
    for (size_t i = 0; i < j["state"]["lanes"].size(); ++i) {
        std::string hue = j["state"]["lanes"][i]["hue"];
        EXPECT_EQ(hue.size(), 7u) << "Lane " << i << " hue wrong length";
        EXPECT_EQ(hue[0], '#') << "Lane " << i << " hue missing # prefix";
    }
}

TEST(BridgeContract, LaneRoleIsValidEnum) {
    auto j = serializeInitPreset();
    auto schema = loadSchema();
    auto validRoles = schema["definitions"]["lane"]["properties"]["role"]["enum"];

    for (size_t i = 0; i < j["state"]["lanes"].size(); ++i) {
        std::string role = j["state"]["lanes"][i]["role"];
        bool found = false;
        for (const auto& r : validRoles) {
            if (r == role) {
                found = true;
                break;
            }
        }
        EXPECT_TRUE(found) << "Lane " << i << " has invalid role: " << role;
    }
}

TEST(BridgeContract, LaneSubdivisionIsValidEnum) {
    auto j = serializeInitPreset();
    auto schema = loadSchema();
    auto validSubs = schema["definitions"]["lane"]["properties"]["subdivision"]["enum"];

    for (size_t i = 0; i < j["state"]["lanes"].size(); ++i) {
        int sub = j["state"]["lanes"][i]["subdivision"];
        bool found = false;
        for (const auto& s : validSubs) {
            if (s == sub) {
                found = true;
                break;
            }
        }
        EXPECT_TRUE(found) << "Lane " << i << " has invalid subdivision: " << sub;
    }
}

// Verify escapeJsonString handles special characters
TEST(BridgeContract, EscapeJsonStringSpecialChars) {
    EXPECT_EQ(poly::escapeJsonString("hello"), "\"hello\"");
    EXPECT_EQ(poly::escapeJsonString("a\"b"), "\"a\\\"b\"");
    EXPECT_EQ(poly::escapeJsonString("a\\b"), "\"a\\\\b\"");
    EXPECT_EQ(poly::escapeJsonString("a\nb"), "\"a\\nb\"");
    EXPECT_EQ(poly::escapeJsonString(""), "\"\"");
}

// ---------------------------------------------------------------------------
// M068 S03 T02: Saved-state migration mirrored through the WebUI bridge
// ---------------------------------------------------------------------------
// The pre-Bjorklund -> Bjorklund migration (euclideanMigrationDelta) is applied
// exactly once, in the shared readLaneConfig funnel that feeds BOTH native
// setState (PolyProcessor) and the controller state the WebUI serializes
// (PolyControllerBase::setComponentState -> cachedState -> pushState). The
// bridge is therefore downstream of an already-migrated GrooveState — applying
// the delta again here would double-migrate. These tests pin the invariant that
// makes that placement correct: the bridge emits the SAME euclidean() pattern
// the engine renders, so a migrated rotation surfaces byte-identically through
// the bridge as it does through the native path.

static json serializeSingleLane(int steps, int hits, int rotation) {
    poly::GrooveState gs{};
    gs.activeLaneCount = 1;
    gs.lanes[0].id = 0;
    gs.lanes[0].cycle = {steps, 16};
    gs.lanes[0].hitCount = hits;
    gs.lanes[0].rotation = rotation;
    gs.lanes[0].midiNote = 36;
    gs.lanes[0].baseVelocity = 100;
    gs.lanes[0].probability = 1.0f;

    poly::SceneState ss{};
    auto names = kDefaultLaneNames;
    std::string jsonStr = poly::grooveStateToJson(gs, ss, testLaneName, &names, "Test");
    return json::parse(jsonStr)["state"]["lanes"][static_cast<size_t>(0)];
}

// The bridge's serialized pattern must equal the engine's euclidean() output for
// the same (hits, steps, rotation). This is the consistency guarantee: whatever
// rotation the shared migration produces, the bridge shows what the engine plays.
TEST(BridgeMigration, BridgePatternMatchesEngineEuclidean) {
    for (int steps = 2; steps <= 16; ++steps) {
        for (int hits = 1; hits < steps; ++hits) {
            for (int rot = 0; rot < steps; ++rot) {
                auto lane = serializeSingleLane(steps, hits, rot);
                std::array<bool, poly::kMaxSteps> expected{};
                poly::euclidean(hits, steps, rot, expected);
                ASSERT_EQ(lane["pattern"].size(), static_cast<size_t>(steps));
                for (int i = 0; i < steps; ++i) {
                    EXPECT_EQ(lane["pattern"][static_cast<size_t>(i)].get<int>(), expected[i] ? 1 : 0)
                        << "steps=" << steps << " hits=" << hits << " rot=" << rot << " i=" << i;
                }
            }
        }
    }
}

// End-to-end mirror of the migration through the bridge: a pre-switch lane stored
// rotation 0 under the retired Bresenham generator (step i pulses iff
// (i*k) mod n < k). The migration rewrites its rotation to euclideanMigrationDelta.
// Fed that migrated rotation, the bridge must emit exactly the legacy pattern —
// proving a pre-switch project loaded via the bridge path renders as it always did.
TEST(BridgeMigration, MigratedRotationSerializesToLegacyBresenhamPattern) {
    for (int steps = 2; steps <= 16; ++steps) {
        for (int hits = 1; hits < steps; ++hits) {
            const int delta = poly::euclideanMigrationDelta(hits, steps);
            const int migratedRot = ((0 + delta) % steps + steps) % steps;
            auto lane = serializeSingleLane(steps, hits, migratedRot);
            ASSERT_EQ(lane["pattern"].size(), static_cast<size_t>(steps));
            for (int i = 0; i < steps; ++i) {
                const bool legacy = ((i * hits) % steps) < hits;
                EXPECT_EQ(lane["pattern"][static_cast<size_t>(i)].get<int>(), legacy ? 1 : 0)
                    << "steps=" << steps << " hits=" << hits << " i=" << i;
            }
        }
    }
}

// ---------------------------------------------------------------------------
// T04: Action Payload Roundtrip Tests (choc JSON parser → value extraction)
// ---------------------------------------------------------------------------
// These verify that JSON payloads produced by JavaScript's JSON.stringify
// round-trip correctly through choc's parser using the same accessor pattern
// as handleAction(). Catches the bug class where choc stores integers as
// int64 but C++ extraction used strict type accessors that throw on mismatch.

TEST(BridgeActionContract, ChocInt64ToInt32Conversion) {
    auto v = choc::json::parse(R"({"x": 42})");
    EXPECT_EQ(v["x"].get<int32_t>(), 42);
}

TEST(BridgeActionContract, ChocInt64ToDoubleConversion) {
    auto v = choc::json::parse(R"({"x": 0})");
    EXPECT_DOUBLE_EQ(v["x"].get<double>(), 0.0);
}

TEST(BridgeActionContract, ToggleStepPayload) {
    auto msg = choc::json::parse(R"({"type":"action","v":1,"name":"toggleStep","payload":{"lane":2,"step":7}})");
    auto p = msg["payload"];
    EXPECT_EQ(p["lane"].get<int32_t>(), 2);
    EXPECT_EQ(p["step"].get<int32_t>(), 7);
}

TEST(BridgeActionContract, SetEuclidPayloadAllFields) {
    auto msg = choc::json::parse(
        R"({"type":"action","v":1,"name":"setEuclid","payload":{"lane":1,"steps":8,"hits":5,"rotation":2}})");
    auto p = msg["payload"];
    EXPECT_EQ(p["lane"].get<int32_t>(), 1);
    EXPECT_EQ(p["steps"].get<int32_t>(), 8);
    EXPECT_EQ(p["hits"].get<int32_t>(), 5);
    EXPECT_EQ(p["rotation"].get<int32_t>(), 2);
}

TEST(BridgeActionContract, SetEuclidPayloadPartial) {
    auto msg = choc::json::parse(R"({"type":"action","v":1,"name":"setEuclid","payload":{"lane":0,"steps":16}})");
    auto p = msg["payload"];
    EXPECT_EQ(p["lane"].get<int32_t>(), 0);
    EXPECT_TRUE(p.hasObjectMember("steps"));
    EXPECT_FALSE(p.hasObjectMember("hits"));
    EXPECT_FALSE(p.hasObjectMember("rotation"));
    EXPECT_EQ(p["steps"].get<int32_t>(), 16);
}

// M035 S02 T04: the fitMidi drop payload carries the .mid file as a JSON number[]
// (0-255) so it survives the plugin bridge's JSON.stringify. This mirrors exactly
// how web_ui_view.cpp::handleAction extracts lane + bytes before handing the blob
// to poly::importMidiToLane, catching the byte-array round-trip bug class.
TEST(BridgeActionContract, FitMidiPayloadBytesRoundtrip) {
    auto msg = choc::json::parse(
        R"({"type":"action","v":1,"name":"fitMidi","payload":{"lane":3,"bytes":[77,84,104,100,0,255]}})");
    auto p = msg["payload"];
    EXPECT_EQ(p["lane"].get<int32_t>(), 3);
    ASSERT_TRUE(p.hasObjectMember("bytes"));
    ASSERT_TRUE(p["bytes"].isArray());
    const auto& bytesVal = p["bytes"];
    ASSERT_EQ(bytesVal.size(), 6u);
    std::vector<uint8_t> bytes;
    for (uint32_t i = 0; i < bytesVal.size(); ++i)
        bytes.push_back(static_cast<uint8_t>(bytesVal[i].get<int32_t>() & 0xFF));
    const std::vector<uint8_t> expected = {'M', 'T', 'h', 'd', 0, 255};
    EXPECT_EQ(bytes, expected);
}

// M035 S03 T04: revertImport is the {lane}-only counterpart to fitMidi. The
// plugin's handleAction extracts just `lane` and restores the pre-import snapshot;
// no LaneConfig ever crosses the bridge (D039). This pins the payload shape the
// handler parses.
TEST(BridgeActionContract, RevertImportPayloadLaneOnly) {
    auto msg = choc::json::parse(R"({"type":"action","v":1,"name":"revertImport","payload":{"lane":3}})");
    EXPECT_EQ(std::string(msg["name"].toString()), "revertImport");
    auto p = msg["payload"];
    EXPECT_EQ(p["lane"].get<int32_t>(), 3);
    // {lane}-only contract: no LaneConfig fields ride along.
    EXPECT_FALSE(p.hasObjectMember("bytes"));
    EXPECT_FALSE(p.hasObjectMember("steps"));
    EXPECT_FALSE(p.hasObjectMember("pattern"));
}

TEST(BridgeActionContract, SetCellsPayloadWithArray) {
    auto msg = choc::json::parse(R"({"type":"action","v":1,"name":"setCells","payload":{"lane":3,"cells":[2,3,2]}})");
    auto p = msg["payload"];
    EXPECT_EQ(p["lane"].get<int32_t>(), 3);
    EXPECT_TRUE(p.hasObjectMember("cells"));
    EXPECT_FALSE(p["cells"].isVoid());
    EXPECT_EQ(static_cast<int>(p["cells"].size()), 3);
    EXPECT_EQ(p["cells"][static_cast<uint32_t>(0)].get<int32_t>(), 2);
    EXPECT_EQ(p["cells"][static_cast<uint32_t>(1)].get<int32_t>(), 3);
    EXPECT_EQ(p["cells"][static_cast<uint32_t>(2)].get<int32_t>(), 2);
}

TEST(BridgeActionContract, SetCellsPayloadNull) {
    auto msg = choc::json::parse(R"({"type":"action","v":1,"name":"setCells","payload":{"lane":0,"cells":null}})");
    auto p = msg["payload"];
    EXPECT_EQ(p["lane"].get<int32_t>(), 0);
    EXPECT_TRUE(p["cells"].isVoid());
}

TEST(BridgeActionContract, SetFixedStepPayload) {
    auto msg =
        choc::json::parse(R"({"type":"action","v":1,"name":"setFixedStep","payload":{"lane":1,"step":3,"on":true}})");
    auto p = msg["payload"];
    EXPECT_EQ(p["lane"].get<int32_t>(), 1);
    EXPECT_EQ(p["step"].get<int32_t>(), 3);
    EXPECT_TRUE(p["on"].getBool());
}

TEST(BridgeActionContract, SetMicroTimingPayload) {
    auto msg =
        choc::json::parse(R"({"type":"action","v":1,"name":"setMicroTiming","payload":{"lane":0,"step":5,"ms":-10}})");
    auto p = msg["payload"];
    EXPECT_EQ(p["lane"].get<int32_t>(), 0);
    EXPECT_EQ(p["step"].get<int32_t>(), 5);
    EXPECT_DOUBLE_EQ(p["ms"].get<double>(), -10.0);
}

TEST(BridgeActionContract, SetCaptureBarsPayload) {
    auto msg = choc::json::parse(R"({"type":"action","v":1,"name":"setCaptureBars","payload":{"bars":16}})");
    auto p = msg["payload"];
    EXPECT_EQ(p["bars"].get<int32_t>(), 16);
    // Inverse of processor's norm -> 1 + round(norm*31) mapping.
    const double norm = static_cast<double>(p["bars"].get<int32_t>() - 1) / 31.0;
    EXPECT_EQ(1 + static_cast<int>(std::round(norm * 31.0)), 16);
}

TEST(BridgeActionContract, SetEnvelopePayload) {
    auto msg = choc::json::parse(
        R"({"type":"action","v":1,"name":"setEnvelope","payload":{"lane":2,"index":0,"envelope":{"target":"Velocity","period":4.0,"depth":0.3,"on":true}}})");
    auto p = msg["payload"];
    EXPECT_EQ(p["lane"].get<int32_t>(), 2);
    EXPECT_EQ(p["index"].get<int32_t>(), 0);
    auto env = p["envelope"];
    EXPECT_FALSE(env.isVoid());
    EXPECT_EQ(std::string(env["target"].toString()), "Velocity");
    EXPECT_DOUBLE_EQ(env["period"].get<double>(), 4.0);
    EXPECT_DOUBLE_EQ(env["depth"].get<double>(), 0.3);
    EXPECT_TRUE(env["on"].getBool());
}

TEST(BridgeActionContract, SetEnvelopePayloadNull) {
    auto msg = choc::json::parse(
        R"({"type":"action","v":1,"name":"setEnvelope","payload":{"lane":1,"index":0,"envelope":null}})");
    auto p = msg["payload"];
    EXPECT_EQ(p["lane"].get<int32_t>(), 1);
    EXPECT_EQ(p["index"].get<int32_t>(), 0);
    EXPECT_TRUE(p["envelope"].isVoid());
}

TEST(BridgeActionContract, SelectScenePayload) {
    auto msg = choc::json::parse(R"({"type":"action","v":1,"name":"selectScene","payload":{"scene":"B"}})");
    EXPECT_EQ(std::string(msg["payload"]["scene"].toString()), "B");
}

TEST(BridgeActionContract, ApplyPresetPayload) {
    auto msg = choc::json::parse(R"({"type":"action","v":1,"name":"applyPreset","payload":{"index":3}})");
    EXPECT_EQ(msg["payload"]["index"].get<int32_t>(), 3);
}

TEST(BridgeActionContract, ApplyPresetPayloadInit) {
    auto msg = choc::json::parse(R"({"type":"action","v":1,"name":"applyPreset","payload":{"index":-1}})");
    EXPECT_EQ(msg["payload"]["index"].get<int32_t>(), -1);
}

TEST(BridgeActionContract, ChainRemoveEntryPayload) {
    auto msg = choc::json::parse(R"({"type":"action","v":1,"name":"chainRemoveEntry","payload":{"index":2}})");
    EXPECT_EQ(msg["payload"]["index"].get<int32_t>(), 2);
}

TEST(BridgeActionContract, SetNoteMapPayload) {
    auto msg = choc::json::parse(R"({"type":"action","v":1,"name":"setNoteMap","payload":{"note":60,"output":62}})");
    auto p = msg["payload"];
    EXPECT_EQ(p["note"].get<int32_t>(), 60);
    EXPECT_EQ(p["output"].get<int32_t>(), 62);
}

TEST(BridgeActionContract, SetAccentPayload) {
    auto msg =
        choc::json::parse(R"({"type":"action","v":1,"name":"setAccent","payload":{"lane":0,"step":3,"value":1}})");
    auto p = msg["payload"];
    EXPECT_EQ(p["lane"].get<int32_t>(), 0);
    EXPECT_EQ(p["step"].get<int32_t>(), 3);
    EXPECT_DOUBLE_EQ(p["value"].get<double>(), 1.0);
}

TEST(BridgeActionContract, EmptyPayloadActions) {
    for (const char* action : {"togglePlay", "exportRequest", "chainAddEntry", "resetNoteMap"}) {
        std::string j = std::string(R"({"type":"action","v":1,"name":")") + action + R"(","payload":{}})";
        auto msg = choc::json::parse(j);
        EXPECT_EQ(std::string(msg["type"].toString()), "action");
        EXPECT_EQ(std::string(msg["name"].toString()), action);
    }
}

// ---------------------------------------------------------------------------
// T05: Edit Message Roundtrip Tests (choc JSON parser → paramId + value + gesture)
// ---------------------------------------------------------------------------

TEST(BridgeEditContract, MacroEditBeginGesture) {
    auto msg =
        choc::json::parse(R"({"type":"edit","v":1,"paramId":"macro.complexity","value":0.75,"gesture":"begin"})");
    EXPECT_EQ(std::string(msg["type"].toString()), "edit");
    EXPECT_EQ(std::string(msg["paramId"].toString()), "macro.complexity");
    EXPECT_DOUBLE_EQ(msg["value"].get<double>(), 0.75);
    EXPECT_EQ(std::string(msg["gesture"].toString()), "begin");
    auto id = poly::webui::resolveParamId(msg["paramId"].toString().data());
    ASSERT_TRUE(id.has_value());
    EXPECT_EQ(*id, poly::ParamIDs::kMacroComplexity);
}

TEST(BridgeEditContract, MacroEditPerformGesture) {
    auto msg = choc::json::parse(R"({"type":"edit","v":1,"paramId":"macro.density","value":0.42,"gesture":"perform"})");
    EXPECT_DOUBLE_EQ(msg["value"].get<double>(), 0.42);
    EXPECT_EQ(std::string(msg["gesture"].toString()), "perform");
    auto id = poly::webui::resolveParamId(msg["paramId"].toString().data());
    ASSERT_TRUE(id.has_value());
    EXPECT_EQ(*id, poly::ParamIDs::kMacroDensity);
}

TEST(BridgeEditContract, MacroEditEndGesture) {
    auto msg = choc::json::parse(R"({"type":"edit","v":1,"paramId":"macro.swing","value":0.0,"gesture":"end"})");
    EXPECT_DOUBLE_EQ(msg["value"].get<double>(), 0.0);
    EXPECT_EQ(std::string(msg["gesture"].toString()), "end");
    auto id = poly::webui::resolveParamId(msg["paramId"].toString().data());
    ASSERT_TRUE(id.has_value());
    EXPECT_EQ(*id, poly::ParamIDs::kMacroSwing);
}

TEST(BridgeEditContract, IntegerValueConvertsToDouble) {
    auto msg = choc::json::parse(R"({"type":"edit","v":1,"paramId":"macro.tension","value":0,"gesture":"perform"})");
    EXPECT_DOUBLE_EQ(msg["value"].get<double>(), 0.0);
}

TEST(BridgeEditContract, IntegerOneConvertsToDouble) {
    auto msg = choc::json::parse(R"({"type":"edit","v":1,"paramId":"macro.humanize","value":1,"gesture":"perform"})");
    EXPECT_DOUBLE_EQ(msg["value"].get<double>(), 1.0);
}

TEST(BridgeEditContract, LaneExprEditRoundtrip) {
    auto msg =
        choc::json::parse(R"({"type":"edit","v":1,"paramId":"lane.3.velocity","value":0.88,"gesture":"perform"})");
    auto id = poly::webui::resolveParamId(msg["paramId"].toString().data());
    ASSERT_TRUE(id.has_value());
    EXPECT_EQ(*id, poly::ParamIDs::laneParam(3, poly::ParamIDs::kBaseVelocity));
    EXPECT_DOUBLE_EQ(msg["value"].get<double>(), 0.88);
}

TEST(BridgeEditContract, SceneMorphEditRoundtrip) {
    auto msg = choc::json::parse(R"({"type":"edit","v":1,"paramId":"scene.morph","value":0.5,"gesture":"perform"})");
    auto id = poly::webui::resolveParamId(msg["paramId"].toString().data());
    ASSERT_TRUE(id.has_value());
    EXPECT_EQ(*id, poly::ParamIDs::kSceneMorph);
}

TEST(BridgeEditContract, ChainParamEditRoundtrip) {
    auto msg =
        choc::json::parse(R"({"type":"edit","v":1,"paramId":"chain.entry.0.scene","value":0.5,"gesture":"perform"})");
    auto id = poly::webui::resolveParamId(msg["paramId"].toString().data());
    ASSERT_TRUE(id.has_value());
    EXPECT_EQ(*id, poly::ParamIDs::chainEntryParam(0, poly::ParamIDs::kChainEntryScene));
}

TEST(BridgeEditContract, AllMacroParamIdsResolveFromEditJson) {
    const char* macros[] = {"complexity", "density", "syncopation", "swing", "tension", "humanize"};
    for (auto* name : macros) {
        std::string json =
            R"({"type":"edit","v":1,"paramId":"macro.)" + std::string(name) + R"(","value":0.5,"gesture":"perform"})";
        auto msg = choc::json::parse(json);
        auto id = poly::webui::resolveParamId(msg["paramId"].toString().data());
        EXPECT_TRUE(id.has_value()) << "Failed to resolve macro edit paramId: macro." << name;
    }
}

TEST(BridgeEditContract, EditFixtureMessagesAllResolve) {
    auto fixture = loadFixture("edits.json");
    for (const auto& msg : fixture["messages"]) {
        std::string paramId = msg["paramId"];
        auto id = poly::webui::resolveParamId(paramId.c_str());
        EXPECT_TRUE(id.has_value()) << "Edit fixture paramId unresolved: " << paramId;
        std::string gesture = msg["gesture"];
        EXPECT_TRUE(gesture == "begin" || gesture == "perform" || gesture == "end")
            << "Invalid gesture in fixture: " << gesture << " for " << paramId;
    }
}

TEST(BridgeActionContract, AllSchemaActionsHaveCppHandler) {
    auto schema = loadSchema();
    auto actionNames = schema["definitions"]["msgAction"]["properties"]["name"]["enum"];

    std::set<std::string> cppHandlers = {
        "toggleStep",     "setEuclid",        "setCells",      "setFixedStep",   "setMicroTiming",
        "setEnvelope",    "selectScene",      "applyPreset",   "exportRequest",  "setAccent",
        "chainAddEntry",  "chainRemoveEntry", "resetNoteMap",  "setNoteMap",     "setLaneName",
        "setCaptureBars", "beginMidiDrag",    "fitMidi",       "revertImport",   "loadSpec",
        "undoSpec",       "choosePiece",      "setPieceStart", "setPieceRepeat", "copyPassage",
    };
    std::set<std::string> webOnly = {"togglePlay"};

    for (const auto& name : actionNames) {
        std::string n = name.get<std::string>();
        if (webOnly.count(n))
            continue;
        EXPECT_TRUE(cppHandlers.count(n) > 0) << "Schema action '" << n << "' has no C++ handler in handleAction()";
    }
}

// groove-spec M003/S01: what the page is told about a load. The words can come from a
// person's file, so any of them must arrive as they were written.
TEST(BridgeSpecResult, CarriesEveryFieldWhateverTheText) {
    const std::string awkward = "a \"quote\", a \\, a\nline, a\ttab, \x01, </script> and \xE2\x80\xA8";
    poly::SpecOutcome outcome;
    poly::SpecRefusal first;
    first.kind = "malformed";
    first.reason = awkward;
    first.line = 3;
    first.column = 14;
    poly::SpecRefusal second;
    second.kind = "missing-capability";
    second.lane = "sieve";
    outcome.refusals = {first, second};
    const auto refused = nlohmann::json::parse(poly::specResultToJson("load", false, -1, false, outcome, awkward));
    EXPECT_EQ(
        refused,
        nlohmann::json(
            {{"type", "specResult"},
             {"result",
              {{"ok", false},
               {"action", "load"},
               {"name", awkward},
               {"scene", ""},
               {"piece", false},
               {"laneNames", nlohmann::json::array()},
               {"notices", nlohmann::json::array()},
               {"refusals",
                {{{"kind", "malformed"}, {"reason", awkward}, {"lane", ""}, {"line", 3}, {"column", 14}},
                 {{"kind", "missing-capability"}, {"reason", ""}, {"lane", "sieve"}, {"line", 0}, {"column", 0}}}}}}}));

    poly::SpecOutcome loaded;
    loaded.laneNames[0] = "kick";
    loaded.laneNames[1] = "hat";
    loaded.notices = {awkward, "two"};
    const auto result =
        nlohmann::json::parse(poly::specResultToJson("load", true, 1, false, loaded, "x.json"))["result"];
    EXPECT_EQ(result["ok"], true);
    EXPECT_EQ(result["scene"], "B");
    EXPECT_EQ(result["laneNames"], nlohmann::json({"kick", "hat"}));
    EXPECT_EQ(result["notices"], nlohmann::json({awkward, "two"}));
    EXPECT_EQ(nlohmann::json::parse(poly::specResultToJson("undo", true, 0, false, {}, ""))["result"]["scene"], "A");
}

// groove-spec-v2 M003/S02 (GV21, GV22): the state says what the piece holds, which plays, and
// where it starts.
TEST(BridgePiece, TheStateHoldsThePieceAndItsSettings) {
    poly::GrooveState groove{};
    groove.activeLaneCount = 1;
    auto names = kDefaultLaneNames;
    poly::SceneState scenes{};
    const auto without = json::parse(poly::grooveStateToJson(groove, scenes, testLaneName, &names, "x"))["state"];
    EXPECT_EQ(without["piece"], nullptr);
    EXPECT_EQ(without["plays"], "scenes");
    EXPECT_EQ(without["pieceStart"], json({{"bar", 1}, {"ppq", 0}, {"repeat", false}}));

    scenes.piece.playback = {5, 3.5, true};
    const auto with = json::parse(
        poly::grooveStateToJson(groove, scenes, testLaneName, &names, "x", {R"({"label":"Song"})", true}))["state"];
    EXPECT_EQ(with["piece"], json({{"label", "Song"}}));
    EXPECT_EQ(with["plays"], "piece");
    EXPECT_EQ(with["pieceStart"], json({{"bar", 5}, {"ppq", 14}, {"repeat", true}}));
    EXPECT_EQ(json::parse(poly::specResultToJson("load", true, -1, true, {}, ""))["result"]["piece"], true);
}
