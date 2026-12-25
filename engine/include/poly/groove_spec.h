// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2024-2026 Jim Kennedy
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "poly/piece.h"
#include "poly/scene.h"
#include "poly/types.h"

// Playing groove-spec documents (https://github.com/JimAKennedy/groove-spec).
//
// Everything here allocates. Never call it from the audio thread: load on another
// thread and hand the finished groove over, as every other edit does.
// scripts/check-realtime-safety.sh enforces this for the render path.
namespace poly {

// What Poly can play, as a groove-spec capability declaration in its JSON form. It
// is the only statement of it: the loader checks documents against this, and
// docs/groove-spec-parameters.md explains it.
std::string_view grooveSpecCapabilities();

// One reason a document cannot be played.
struct SpecRefusal {
    std::string kind;        // groove-spec's kind, for example "missing-capability"
    std::string reason;      // a sentence for a person
    std::string lane;        // empty when the refusal names none
    std::string pointer;     // RFC 6901; an empty one names the whole document
    bool hasPointer = false; // false when the refusal has no place in the document
    int64_t line = 0;        // 1-based; 0 when the refusal has no place in the text
    int64_t column = 0;
};

// A document as a complete groove. It starts from GrooveState's defaults, never from
// a groove already playing, so nothing can leak through from the previous one.
struct LoadedSpec {
    GrooveState groove;
    std::array<std::string, kMaxLanes> laneNames; // empty past the last lane
    std::vector<std::string> notices;             // changes made to fit, for a person
};

// The largest document read, in bytes. Reading takes memory in proportion to the text,
// up to about 125 bytes for each byte, and the browser's engine has 16 MB in all.
inline constexpr std::size_t kMaxSpecBytes = 64 * 1024;

// Loads the text of a groove-spec document. The result is either the whole groove or
// every reason it cannot be played; a refused document gives no groove at all. One with an
// arrangement is a piece and no groove, and is refused here.
std::variant<LoadedSpec, std::vector<SpecRefusal>> loadGrooveSpec(std::string_view document);

// A document with an arrangement, as a piece, or the piece a host holds.
struct LoadedPiece {
    std::shared_ptr<const Piece> piece;           // null when a host holds none
    std::array<std::string, kMaxLanes> laneNames; // empty past the last lane
    std::vector<std::string> passageNames;        // one for each passage
    std::vector<double> passageBarPpq;            // a bar of each, in quarter notes; 0 with no meter
    std::vector<std::string> notices;             // changes made to fit, for a person
};

// Loads the text of a groove-spec document that has an arrangement. The result is either
// the whole piece or every reason it cannot be played, Poly's own limits on passages,
// entries and length included: groove-spec's declaration cannot state those. A document
// with no arrangement is refused as "no-arrangement" and nothing else.
std::variant<LoadedPiece, std::vector<SpecRefusal>> loadGroovePiece(std::string_view document);

// What the last document loaded, or passage copied, replaced, so that a person can go back.
struct SpecUndo {
    int scene = -1;       // the scene that was replaced, 0 for A and 1 for B; -1 for none
    GrooveState groove;   // what that scene held
    bool isPiece = false; // the document was a piece, and replaced `piece`
    LoadedPiece piece;    // which may be none
    bool chosen = false;  // whether a piece was chosen then

    bool canGoBack() const { return isPiece || scene >= 0; }
};

// What loading a document came to. It loaded when there are no refusals.
struct SpecOutcome {
    bool isPiece = false; // otherwise it is a groove, in the selected scene
    std::array<std::string, kMaxLanes> laneNames;
    std::vector<std::string> notices;
    std::vector<SpecRefusal> refusals;
};

// Loads a document into a host. One with an arrangement becomes the piece in `held` and is
// chosen. Any other replaces the selected scene, and the scenes are chosen. What it
// replaces goes to `undo`, and nothing else changes: not the other scene, the chain, or
// where a piece starts and whether it repeats. A refused document changes nothing at all.
// Morph blends both scenes, so a groove has no one scene to replace and is refused there.
SpecOutcome loadSpecDocument(SceneState& scenes, LoadedPiece& held, SpecUndo& undo, std::string_view document);

// Copies a passage of the piece to a scene, 0 for A and 1 for B, where it is an ordinary
// groove that can be edited. That scene is selected, and the scenes are chosen. What it held
// goes to `undo`; the piece and the other scene are as they were. Returns false, and changes
// nothing, when there is no such passage or scene.
bool copyPassage(SceneState& scenes, const LoadedPiece& held, SpecUndo& undo, int passage, int scene);

// Puts back what the last of the two above replaced, and whether a piece was chosen. A groove goes
// to the scene it came from, whichever is selected now. Returns false, and changes nothing,
// when there is nothing to go back to.
bool undoSpecDocument(SceneState& scenes, LoadedPiece& held, SpecUndo& undo);

} // namespace poly
