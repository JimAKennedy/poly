// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2024-2026 Jim Kennedy

// groove-spec M003/S01 (PS24). A person's file goes through the plug-in's controller, its
// message and its audio thread. What the page is then shown must match a file of expected
// results, which webui/tests/spec-parity.spec.mjs holds the web preview to as well.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <variant>
#include <vector>

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include "pluginterfaces/vst/ivsteditcontroller.h"

#include "controller_base.h"
#include "plugids.h"
#include "poly/engine.h"
#include "poly/groove_spec.h"
#include "poly/params_def.h"
#include "poly/presets.h"
#include "poly/types.h"
#include "poly_test_host.h"
#include "webui/bridge_serialization.h"

namespace {

using Json = nlohmann::ordered_json;
using poly::PolyControllerBase;
using poly::SpecResult;
using poly::test::PolyTestHost;

const std::string kSet = FIXTURE_DIR "/groove-spec-set.json";
const std::string kExpected = FIXTURE_DIR "/groove-spec-set.expected.json";

Json readJson(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    EXPECT_TRUE(file.good()) << path;
    return Json::parse(file);
}

struct Document {
    std::string name;
    std::string text;
};

std::vector<Document> documents() {
    std::vector<Document> all;
    const Json set = readJson(kSet);
    for (const auto& item : set.at("documents")) {
        Document document{item.at("name").get<std::string>(), item.at("text").get<std::string>()};
        if (item.contains("padTo"))
            document.text.resize(item.at("padTo").get<std::size_t>(), ' ');
        all.push_back(std::move(document));
    }
    return all;
}

std::string textOf(const std::string& name) {
    for (const auto& document : documents())
        if (document.name == name)
            return document.text;
    ADD_FAILURE() << "no document is named " << name;
    return {};
}

// The state the page is sent, less what loading a spec has no part in.
Json shown(PolyControllerBase& controller) {
    const auto nameOf = [](int lane, void* context) -> const std::string& {
        return static_cast<PolyControllerBase*>(context)->laneName(lane);
    };
    Json state = Json::parse(poly::grooveStateToJson(controller.activeScene(), controller.cachedState(), nameOf,
                                                     &controller, controller.presetLabel()))
                     .at("state");
    for (const char* other : {"presets", "noteMap", "chain", "tempo", "morph", "scene"})
        state.erase(other);
    return state;
}

Json described(const SpecResult& result, PolyControllerBase& controller) {
    Json json;
    json["ok"] = result.ok;
    if (result.ok) {
        json["notices"] = result.outcome.notices;
        if (result.isPiece) {
            const auto& held = controller.heldPiece();
            json["piece"] = {{"laneNames", Json::array()}, {"passageNames", held.passageNames}};
            for (const auto& name : held.laneNames)
                if (!name.empty())
                    json["piece"]["laneNames"].push_back(name);
            return json;
        }
        json["state"] = shown(controller);
        return json;
    }
    json["refusals"] = Json::array();
    for (const auto& refusal : result.outcome.refusals)
        json["refusals"].push_back({{"kind", refusal.kind},
                                    {"reason", refusal.reason},
                                    {"lane", refusal.lane},
                                    {"line", refusal.line},
                                    {"column", refusal.column}});
    return json;
}

std::vector<poly::test::MidiEvent> playFourBars(PolyTestHost& host) {
    host.clearEvents();
    host.playBars(4.0, 120.0);
    return host.noteOnEvents();
}

struct Host {
    PolyTestHost plugin;
    Host() { EXPECT_TRUE(plugin.setup()); }
    PolyControllerBase* operator->() { return &plugin.controller(); }
    PolyControllerBase& controller() { return plugin.controller(); }
};

// Counts what the controller tells the host.
class HostEar : public Steinberg::Vst::IComponentHandler, public Steinberg::Vst::IComponentHandler2 {
public:
    virtual ~HostEar() = default;

    int edits = 0;
    int valuesChanged = 0;
    int dirty = 0;

    Steinberg::tresult PLUGIN_API beginEdit(Steinberg::Vst::ParamID) override { return ++edits, Steinberg::kResultOk; }
    Steinberg::tresult PLUGIN_API performEdit(Steinberg::Vst::ParamID, Steinberg::Vst::ParamValue) override {
        return ++edits, Steinberg::kResultOk;
    }
    Steinberg::tresult PLUGIN_API endEdit(Steinberg::Vst::ParamID) override { return ++edits, Steinberg::kResultOk; }
    Steinberg::tresult PLUGIN_API restartComponent(Steinberg::int32 flags) override {
        if (flags & Steinberg::Vst::kParamValuesChanged)
            ++valuesChanged;
        return Steinberg::kResultOk;
    }
    Steinberg::tresult PLUGIN_API setDirty(Steinberg::TBool state) override {
        if (state)
            ++dirty;
        return Steinberg::kResultOk;
    }
    Steinberg::tresult PLUGIN_API requestOpenEditor(Steinberg::FIDString) override { return Steinberg::kResultFalse; }
    Steinberg::tresult PLUGIN_API startGroupEdit() override { return ++edits, Steinberg::kResultOk; }
    Steinberg::tresult PLUGIN_API finishGroupEdit() override { return ++edits, Steinberg::kResultOk; }

    // It lives on the test's stack, longer than the plug-in.
    Steinberg::uint32 PLUGIN_API addRef() override { return 1000; }
    Steinberg::uint32 PLUGIN_API release() override { return 1000; }
    Steinberg::tresult PLUGIN_API queryInterface(const Steinberg::TUID iid, void** object) override {
        *object = nullptr;
        if (Steinberg::FUnknownPrivate::iidEqual(iid, Steinberg::Vst::IComponentHandler::iid) ||
            Steinberg::FUnknownPrivate::iidEqual(iid, Steinberg::FUnknown::iid))
            *object = static_cast<Steinberg::Vst::IComponentHandler*>(this);
        else if (Steinberg::FUnknownPrivate::iidEqual(iid, Steinberg::Vst::IComponentHandler2::iid))
            *object = static_cast<Steinberg::Vst::IComponentHandler2*>(this);
        return *object ? Steinberg::kResultOk : Steinberg::kNoInterface;
    }
};

} // namespace

// Run with POLY_WRITE_SPEC_RESULTS=1 to write the file after a change that is meant, and
// read the difference before committing it.
TEST(GrooveSpecInPlugin, EveryDocumentGivesTheExpectedResult) {
    Json found = Json::object();
    for (const auto& document : documents()) {
        Host host;
        const auto result = host->loadSpec(document.text, "my-groove.json");
        found[document.name] = described(result, host.controller());
    }
    if (std::getenv("POLY_WRITE_SPEC_RESULTS")) {
        std::ofstream(kExpected, std::ios::binary) << found.dump(1) << "\n";
        GTEST_SKIP() << "wrote " << kExpected;
    }
    const Json expected = readJson(kExpected);
    ASSERT_EQ(found.size(), expected.size());
    for (const auto& [name, result] : expected.items())
        EXPECT_EQ(found.at(name).dump(1), result.dump(1)) << name;
}

// The audio thread holds what the page shows, and plays what the engine alone plays.
TEST(GrooveSpecInPlugin, PlaysWhatTheEnginePlays) {
    int loaded = 0;
    for (const auto& document : documents()) {
        SCOPED_TRACE(document.name);
        const auto alone = poly::loadGrooveSpec(document.text);
        Host host;
        host->replaceActiveScene(poly::makeFactoryPreset(0));
        const auto before = playFourBars(host.plugin);
        const auto result = host->loadSpec(document.text, "x.json");
        if (result.isPiece)
            continue; // piece_host_tests.cpp
        const auto heard = playFourBars(host.plugin);
        ASSERT_EQ(result.ok, std::holds_alternative<poly::LoadedSpec>(alone));
        if (!result.ok) {
            ASSERT_EQ(heard.size(), before.size());
            for (std::size_t i = 0; i < heard.size(); ++i)
                EXPECT_EQ(heard[i].pitch, before[i].pitch);
            EXPECT_EQ(host.plugin.handshakeApplied().scene, 1u) << "only the preset was sent";
            continue;
        }
        ++loaded;
        poly::Engine engine;
        poly::NoteEventBuffer buffer;
        std::vector<poly::NoteEvent> wanted;
        // The same blocks the test host plays.
        const double step = host.plugin.ppqPerBlock(120.0);
        for (double at = 0.0; at < 16.0; at += step) {
            poly::TransportContext transport{};
            transport.ppqStart = at;
            transport.ppqEnd = at + step;
            transport.tempo = 120.0;
            transport.playing = true;
            engine.renderRange(transport, std::get<poly::LoadedSpec>(alone).groove, buffer);
            wanted.insert(wanted.end(), buffer.events.begin(),
                          buffer.events.begin() + static_cast<std::ptrdiff_t>(buffer.count));
        }
        const auto order = [](double a, int p, double b, int q) { return a != b ? a < b : p < q; };
        std::sort(wanted.begin(), wanted.end(),
                  [&](const auto& a, const auto& b) { return order(a.ppqPosition, a.pitch, b.ppqPosition, b.pitch); });
        auto sorted = heard;
        std::sort(sorted.begin(), sorted.end(),
                  [&](const auto& a, const auto& b) { return order(a.ppqPosition, a.pitch, b.ppqPosition, b.pitch); });
        ASSERT_EQ(sorted.size(), wanted.size());
        for (std::size_t i = 0; i < sorted.size(); ++i) {
            EXPECT_NEAR(sorted[i].ppqPosition, wanted[i].ppqPosition, 1e-9);
            EXPECT_EQ(sorted[i].pitch, wanted[i].pitch);
            EXPECT_FLOAT_EQ(sorted[i].velocity, wanted[i].velocity);
        }
    }
    EXPECT_EQ(loaded, 11);
}

TEST(GrooveSpecInPlugin, TheHostSeesTheGrooveAndRecordsNoEdits) {
    HostEar ear;
    {
        Host host;
        host->setComponentHandler(&ear);
        ASSERT_TRUE(host->loadSpec(textOf("psappha"), "psappha.json").ok);
        EXPECT_EQ(ear.edits, 0) << "an edit would be recorded as automation";
        EXPECT_EQ(ear.valuesChanged, 1);
        EXPECT_EQ(ear.dirty, 1);
        ASSERT_TRUE(host->undoSpec().ok);
        EXPECT_EQ(ear.valuesChanged, 2);
        EXPECT_EQ(ear.dirty, 2);
        ASSERT_FALSE(host->loadSpec("{", "bad.json").ok);
        ASSERT_FALSE(host->undoSpec().ok);
        EXPECT_EQ(ear.valuesChanged, 2) << "nothing changed, so there is nothing to tell";
        EXPECT_EQ(ear.dirty, 2);
        host->setComponentHandler(nullptr);
    }
}

// Opening a project sets every parameter from its groove. A load must leave the same.
TEST(GrooveSpecInPlugin, EveryParameterFollowsTheGroove) {
    for (const auto& document : documents()) {
        SCOPED_TRACE(document.name);
        Host loaded;
        ASSERT_TRUE(loaded.plugin.feedComponentState(poly::SceneState{})); // as a new track does
        loaded->replaceActiveScene(poly::makeFactoryPreset(3));
        if (!loaded->loadSpec(document.text, "x.json").ok)
            continue;
        Host opened;
        ASSERT_TRUE(opened.plugin.feedComponentState(loaded->cachedState()));
        for (Steinberg::int32 i = 0; i < loaded->getParameterCount(); ++i) {
            Steinberg::Vst::ParameterInfo info{};
            ASSERT_EQ(loaded->getParameterInfo(i, info), Steinberg::kResultOk);
            EXPECT_EQ(loaded->getParamNormalized(info.id), opened->getParamNormalized(info.id)) << info.id;
        }
    }
}

TEST(GrooveSpecInPlugin, GoingBackRestoresTheSceneItsLabelAndItsNames) {
    Host host;
    host->mutableCachedState().select = poly::SceneSelect::B;
    host->replaceActiveScene(poly::makeFactoryPreset(4));
    host->setPresetLabel("Before");
    host->setLaneName(1, "My clap");
    const auto before = shown(host.controller());

    const auto loaded = host->loadSpec(textOf("readme"), "one.two.json");
    ASSERT_TRUE(loaded.ok);
    EXPECT_EQ(loaded.scene, 1);
    EXPECT_EQ(host->presetLabel(), "one.two");
    EXPECT_EQ(host->laneName(1), "snare");
    EXPECT_EQ(host->laneName(5), "Tom Lo") << "a lane the spec does not have keeps no other name";

    // From the other scene, as a person who has switched away would.
    host->mutableCachedState().select = poly::SceneSelect::A;
    const auto back = host->undoSpec();
    ASSERT_TRUE(back.ok);
    EXPECT_EQ(back.scene, 1);
    host->mutableCachedState().select = poly::SceneSelect::B;
    EXPECT_EQ(shown(host.controller()).dump(), before.dump());
    host.plugin.processBlock(0.0, 120.0, false);
    EXPECT_EQ(host.plugin.handshakeDrops().scene + host.plugin.handshakeApplied().scene, 3u);
    EXPECT_FALSE(host->undoSpec().ok) << "one step only";
}

TEST(GrooveSpecInPlugin, GoingBackLeavesNamesAPresetHasSetSince) {
    Host host;
    host->setLaneName(0, "Mine");
    ASSERT_TRUE(host->loadSpec(textOf("readme"), "readme.json").ok);
    // A preset in the other scene. The scenes share their names.
    host->mutableCachedState().select = poly::SceneSelect::B;
    host->replaceActiveScene(poly::makeFactoryPreset(1));
    host->resetLaneNames();
    host->setLaneName(0, "Preset lane");
    ASSERT_TRUE(host->undoSpec().ok);
    EXPECT_EQ(host->laneName(0), "Preset lane");
}

TEST(GrooveSpecInPlugin, AnotherProjectEndsTheOffer) {
    Host host;
    ASSERT_TRUE(host->loadSpec(textOf("readme"), "readme.json").ok);
    ASSERT_TRUE(host.plugin.feedComponentState(poly::SceneState{}));
    EXPECT_FALSE(host->undoSpec().ok);
}

TEST(GrooveSpecInPlugin, MorphHasNoOneSceneToLoadInto) {
    Host host;
    host->mutableCachedState().select = poly::SceneSelect::Morph;
    const auto result = host->loadSpec(textOf("readme"), "readme.json");
    ASSERT_EQ(result.outcome.refusals.size(), 1u);
    EXPECT_EQ(result.outcome.refusals[0].kind, "no-single-scene");
    host.plugin.processBlock(0.0, 120.0, false);
    EXPECT_EQ(host.plugin.handshakeApplied().scene, 0u);
}

// PS25: the project keeps all of it. The guide's example is one of the documents, read from
// the file the guide shows. tests/cubase/e2e/groove-spec.spec.ts does the same in Cubase.
TEST(GrooveSpecInPlugin, ALoadedGrooveIsSavedWithTheProject) {
    std::ifstream file(FIXTURE_DIR "/../../site/public/examples/groove-spec.json", std::ios::binary);
    const std::string example{std::istreambuf_iterator<char>(file), {}};
    ASSERT_EQ(Json::parse(example), Json::parse(textOf("readme")));

    for (const std::string& text : {example, textOf("psappha")}) {
        Host first;
        ASSERT_TRUE(first->loadSpec(text, "example.json").ok);
        const auto notes = playFourBars(first.plugin);
        ASSERT_FALSE(notes.empty());
        const auto project = first.plugin.saveFullPluginState();
        ASSERT_FALSE(project.empty());

        Host second;
        ASSERT_NE(shown(second.controller()), shown(first.controller()));
        ASSERT_TRUE(second.plugin.loadFullPluginState(project));
        EXPECT_EQ(shown(second.controller()), shown(first.controller()));
        EXPECT_EQ(second->presetLabel(), "example");

        const auto again = playFourBars(second.plugin);
        ASSERT_EQ(again.size(), notes.size());
        for (std::size_t i = 0; i < notes.size(); ++i) {
            EXPECT_EQ(again[i].ppqPosition, notes[i].ppqPosition) << i;
            EXPECT_EQ(again[i].pitch, notes[i].pitch) << i;
            EXPECT_EQ(again[i].velocity, notes[i].velocity) << i;
        }
    }
}

TEST(GrooveSpecInPlugin, AnyFileNameSurvivesTheProject) {
    const std::string accented = "\xC3\xA9"; // one letter, two bytes
    std::string longName = "x";
    for (int i = 0; i < 150; ++i)
        longName += accented;
    for (const auto& [file, label] :
         std::vector<std::pair<std::string, std::string>>{{"plain", "plain"},
                                                          {".json", "Groove spec"},
                                                          {"", "Groove spec"},
                                                          {std::string(300, 'a') + ".json", std::string(255, 'a')},
                                                          {longName + ".json", longName.substr(0, 255)}}) {
        Host host;
        ASSERT_TRUE(host->loadSpec(textOf("readme"), file).ok);
        EXPECT_EQ(host->presetLabel(), label);
        host.plugin.processBlock(0.0, 120.0, false);
        const auto project = host.plugin.saveFullPluginState();
        Host reopened;
        ASSERT_TRUE(reopened.plugin.loadFullPluginState(project));
        EXPECT_EQ(reopened->presetLabel(), label);
        EXPECT_EQ(reopened->laneName(2), "hat");
    }
}

// groove-spec-v2 GV04. An accent set in the editor reaches the audio thread in this
// message. The strongest is a little over 1, and nothing on the way may cut it down.
TEST(GrooveSpecInPlugin, TheStrongestAccentAPersonSetsIsPlayed) {
    Host host;
    ASSERT_TRUE(host->loadSpec(textOf("readme"), "readme.json").ok);
    playFourBars(host.plugin);
    std::array<float, poly::kMaxSteps> accents{};
    accents[4] = (110.0f - 64.0f) / (0.6f * 63.0f);
    host.plugin.injectAccentMask(0, accents);
    std::vector<long> kick;
    for (const auto& note : playFourBars(host.plugin))
        if (note.pitch == 36)
            kick.push_back(std::lround(note.velocity * 127.0f));
    ASSERT_GE(kick.size(), 4u);
    EXPECT_EQ(std::vector<long>(kick.begin(), kick.begin() + 4), (std::vector<long>{64, 110, 64, 64}));
}
