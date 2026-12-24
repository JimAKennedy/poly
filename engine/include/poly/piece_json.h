// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2024-2026 Jim Kennedy
#pragma once

#include <string>

#include "poly/groove_spec.h"
#include "poly/piece.h"

namespace poly {

// What the page is told about a piece, as JSON. The plugin and the browser's engine both use
// these, so that a piece looks the same in both. webui/bridge.schema.json gives the shape.
// They allocate: never on the audio thread.

// A JSON string, with its quotes.
std::string escapeJsonString(const std::string& s);

// The passages, with the lanes each plays, and the entries. "null" when there is no piece.
std::string pieceToJson(const LoadedPiece& held, const std::string& label);

std::string piecePositionToJson(const PiecePosition& position);

} // namespace poly
