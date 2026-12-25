// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2024-2026 Jim Kennedy
#pragma once

#include <array>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include "public.sdk/source/vst/vsteditcontroller.h"

#include "poly/groove_spec.h"
#include "poly/scene.h"
#include "ui_snapshot.h"

namespace poly {

// What loading a groove spec, or going back, came to.
struct SpecResult {
    bool ok = false;
    bool isPiece = false; // the piece changed, and no scene
    int scene = -1;       // 0 is A, 1 is B; the scene that changed, when `ok` and not `isPiece`
    SpecOutcome outcome;
};

// VSTGUI-free portion of the plugin controller.
//
// Split rationale: `PolyController` (controller.h) additionally inherits
// VSTGUI::VST3EditorDelegate and overrides `createView`/`createCustomView`,
// which pulls VSTGUI into every translation unit that includes it. The
// state-serialization, notify(), and message-send code is UI-independent,
// so we host it here so `poly_host_tests` can link a real controller
// without the VSTGUI dependency.
class PolyControllerBase : public Steinberg::Vst::EditControllerEx1 {
public:
    Steinberg::tresult PLUGIN_API initialize(Steinberg::FUnknown* context) override;
    Steinberg::tresult PLUGIN_API setComponentState(Steinberg::IBStream* state) override;
    Steinberg::tresult PLUGIN_API getState(Steinberg::IBStream* state) override;
    Steinberg::tresult PLUGIN_API setState(Steinberg::IBStream* state) override;
    Steinberg::tresult PLUGIN_API notify(Steinberg::Vst::IMessage* message) override;
    Steinberg::tresult PLUGIN_API disconnect(Steinberg::Vst::IConnectionPoint* other) override;

    const SceneState& cachedState() const { return cachedState_; }
    SceneState& mutableCachedState() { return cachedState_; }
    const GrooveState& activeScene() const {
        return (cachedState_.select == SceneSelect::B) ? cachedState_.sceneB : cachedState_.sceneA;
    }
    GrooveState& mutableActiveScene() {
        return (cachedState_.select == SceneSelect::B) ? cachedState_.sceneB : cachedState_.sceneA;
    }
    void sendNoteMap();
    void sendCellSizes(int laneIndex);
    void sendTimelinePattern(int laneIndex);
    void sendMicroTiming(int laneIndex);
    void sendEnvelopeUpdate(int laneIndex, int envelopeIndex);
    void sendAccentMask(int laneIndex);
    // Sends all of a scene, 0 for A and 1 for B. The audio thread swaps it in between two
    // blocks, so nothing plays half of it. Use it to replace a groove: the functions above
    // are for one edit, and each has room for one waiting message only.
    void sendScene(int scene);
    // Puts a whole groove in the selected scene (A while Morph is selected), and tells the
    // audio thread and the host.
    void replaceActiveScene(const GrooveState& groove);

    // Loads any groove-spec document, as the web preview does. One with an arrangement
    // becomes the piece, and is chosen; any other replaces the selected scene, and the
    // scenes are chosen. A refused one changes nothing. `fileName`, without its ending,
    // becomes the label of what it replaced. All of this allocates: message thread only.
    SpecResult loadSpec(std::string_view document, const std::string& fileName);
    // Puts back what the last load, or copy, replaced, its label and names, and which was chosen. The
    // scenes share their lane names, so names a preset has set since are left alone.
    SpecResult undoSpec();
    // Copies a passage of the piece to a scene, 0 for A and 1 for B, and chooses that scene.
    // It is an ordinary groove there, and undoSpec() puts back what it replaced.
    SpecResult copyPassage(int passage, int scene);
    // Selects A, B or Morph, as an edit a host can record. It does not choose the scenes
    // over a piece.
    void chooseScene(SceneSelect scene);
    // What Export writes: the whole piece while it is chosen, and otherwise the scenes for the
    // bars of the capture length, or one lane of them (-1 for all). Message thread only.
    std::vector<uint8_t> renderExport(int laneFilter) const;
    // The piece last loaded, with its names, or none. Loading a groove leaves it here.
    const LoadedPiece& heldPiece() const { return heldPiece_; }
    const std::string& pieceLabel() const { return pieceLabel_; }
    // Sends the piece, or that there is none, with where it starts, whether it repeats and
    // whether it is chosen. The second sends those settings alone.
    void sendPiece();
    void sendPieceSettings();

    // What a person chooses about the piece. The first is an edit of the parameter, as a
    // click on a scene is, so a host can record it. The others are settings of the project.
    void choosePiece(bool piece);
    // From 1. The bar is fixed with the time signature the song has now; see PiecePlayback.
    void setPieceStart(int bar);
    void setPieceRepeat(bool repeat);

    // What the page shows. The first is "null" without a piece; the last is empty while the
    // scenes play. bridge.schema.json has the shapes.
    const std::string& pieceJson() const { return pieceJson_; }
    bool playsPiece() const;
    std::string piecePositionJson() const;

    bool hasPendingSmf() const { return !pendingSmfData_.empty(); }
    std::vector<uint8_t> consumeSmfData() { return std::move(pendingSmfData_); }

    bool hasDragSmf() const { return !dragSmfCache_.empty(); }
    const std::vector<uint8_t>& dragSmfData() const { return dragSmfCache_; }

    const std::string& laneName(int lane) const { return laneNames_[lane]; }
    void setLaneName(int lane, const std::string& name);
    void resetLaneNames();

    // Cosmetic label of the last-applied preset (e.g. "Tresillo Fire", "Init"),
    // tracked PER SCENE because a preset applies to the active scene only. Source
    // of truth for the header label; persisted in v3 controller state so it
    // survives project reload. The WebUI/native header read it back on state
    // restore. Tweaking a lane after loading a preset does NOT clear it — it is
    // a "this started from" label, not a live identity.
    //
    // presetLabel() returns the label for the CURRENTLY selected scene, and an
    // empty string during Morph (an interpolation of A and B is not "a preset").
    // setPresetLabel() writes the label for the selected scene (Morph writes A,
    // the safe fallback — a preset cannot be meaningfully applied to a blend).
    const std::string& presetLabel() const {
        static const std::string kEmpty;
        switch (cachedState_.select) {
        case SceneSelect::B:
            return sceneBLabel_;
        case SceneSelect::Morph:
            return kEmpty;
        case SceneSelect::A:
        default:
            return sceneALabel_;
        }
    }
    void setPresetLabel(const std::string& label) {
        if (cachedState_.select == SceneSelect::B)
            sceneBLabel_ = label;
        else
            sceneALabel_ = label;
    }

    uint32_t stateGeneration() const { return stateGeneration_; }
    // Invariant: the returned pointer is populated by the processor's UISnapshotPtr
    // message on connect() and cleared by disconnect(). Consumers MUST null-check
    // before dereferencing — the pointer is nullptr both before the first connect
    // and while disconnected between reconnects. See P3 (M046 S02).
    UISnapshot* uiSnapshot() const { return uiSnapshot_; }

protected:
    void registerOutputParameters();
    // Gives every lane, macro and groove parameter its value in the selected scene.
    void publishActiveScene();
    void sceneReplaced(int scene);
    // Names, labels and messages after a load or a copy has replaced the selected scene.
    void grooveReplaced(SpecResult& result, const std::string& label);
    // v1: version + lane names.
    // v2: v1 + writable-param snapshot (pluginval save/restore round-trip). Bumped in M046 S01a.
    // v3: v2 + per-scene preset label strings (header label survives reload). Bumped in M051 S06.
    // v4: v3 + the piece's label, and the names of its lanes and passages. groove-spec-v2 M003/S01.
    static constexpr int kControllerStateVersion = 4;
    // The host moves the choice by automation, and tells the parameter only.
    void followPlaysParameter();
    // Tells the audio thread and the host after the piece, or the choice, has changed.
    void pieceReplaced();
    bool readPieceNames(Steinberg::IBStream* state);
    void describePiece();
    SceneState cachedState_{};
    std::array<std::string, kMaxLanes> laneNames_;
    std::string sceneALabel_ = "Init";
    std::string sceneBLabel_ = "Init";
    LoadedPiece heldPiece_; // the piece the audio thread was given, with its names
    std::string pieceLabel_;
    std::string pieceJson_ = "null"; // made when the piece or a name changes, as it is long
    SpecUndo specUndo_{};
    std::array<std::string, kMaxLanes> specUndoNames_;
    std::string specUndoLabel_;
    bool specNamesShown_ = false; // the names now shown came from the last spec loaded
    uint32_t stateGeneration_ = 0;
    std::vector<uint8_t> pendingSmfData_;
    std::vector<uint8_t> dragSmfCache_;
    UISnapshot* uiSnapshot_ = nullptr;
};

} // namespace poly
