// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2024-2026 Jim Kennedy
#pragma once

#include "poly/piece.h"
#include "poly/scene.h"
#include "poly/types.h"

namespace poly {

// Clamp every field of a deserialized state into the ranges the engine's
// render path assumes. Deserialization (state_io.h) reads raw bytes from
// host-provided streams; a corrupted or hostile preset must never be able to
// index past fixed-size arrays or produce zero-length cycles in
// renderRange(). Idempotent; cheap; called from readGrooveState/
// readSceneState so no caller can forget it.
void sanitizeGrooveState(GrooveState& state);
void sanitizeSceneState(SceneState& scene);

// Where a piece starts, and the length of the bars counted to get there.
void sanitizePieceSettings(PieceSettings& settings);

// The same for a piece. The start of each entry, and the length of the whole, are worked
// out again from the entries' lengths. Returns false when a count, a passage or a length
// is out of range: there is no telling what was meant, so the caller drops the piece.
[[nodiscard]] bool sanitizePiece(Piece& piece);

} // namespace poly
