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
// every reason it cannot be played; a refused document gives no groove at all.
std::variant<LoadedSpec, std::vector<SpecRefusal>> loadGrooveSpec(std::string_view document);

// A document with an arrangement, as a piece.
struct LoadedPiece {
    std::unique_ptr<Piece> piece;                 // never null
    std::array<std::string, kMaxLanes> laneNames; // empty past the last lane
    std::vector<std::string> passageNames;        // one for each passage
    std::vector<std::string> notices;             // changes made to fit, for a person
};

// Loads the text of a groove-spec document that has an arrangement. The result is either
// the whole piece or every reason it cannot be played, Poly's own limits on passages,
// entries and length included: groove-spec's declaration cannot state those.
//
// Nothing plays a piece yet, so grooveSpecCapabilities() still says that Poly performs no
// arrangement, and loadGrooveSpec() refuses one.
std::variant<LoadedPiece, std::vector<SpecRefusal>> loadGroovePiece(std::string_view document);

// The groove a loaded spec replaced, so that a person can go back to it.
struct SpecUndo {
    int scene = -1; // 0 is A, 1 is B, -1 is nothing to go back to
    GrooveState groove;
};

// What loading a spec into a scene came to. It loaded when there are no refusals.
struct SpecOutcome {
    std::array<std::string, kMaxLanes> laneNames;
    std::vector<std::string> notices;
    std::vector<SpecRefusal> refusals;
};

// Loads a spec into the selected scene and keeps the groove it replaces in `undo`.
// Nothing else in `scenes` changes, and a refused document changes neither. Morph
// blends both scenes, so there is no one scene to replace and the load is refused.
SpecOutcome loadGrooveSpecIntoScene(SceneState& scenes, SpecUndo& undo, std::string_view document);

// Puts back the groove the last load replaced, in the scene it came from, whichever is
// selected now. Returns false, and changes nothing, when there is none.
bool undoGrooveSpec(SceneState& scenes, SpecUndo& undo);

} // namespace poly
