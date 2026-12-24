// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2024-2026 Jim Kennedy
#pragma once

#include <array>

#include "poly/types.h"

// A piece: grooves played one after another, each for an exact length. groove-spec calls
// this an arrangement of passages. loadGroovePiece() in groove_spec.h makes one.
namespace poly {

inline constexpr int kMaxPassages = 8;
inline constexpr int kMaxPieceEntries = 64;
inline constexpr int kMaxPieceWholeNotes = 4096;

// One passage's turn. Times are in quarter notes from the start of the piece, and an entry
// ends exactly where the next one starts.
struct PieceEntry {
    int passage = 0;
    double startPpq = 0.0;
    double lengthPpq = 0.0;
};

// Everything a piece plays. A lane has the same place, note and name in every passage, and is
// switched off in one that does not play it.
//
// This is about 150 KB, more than the browser's stack: keep it on the heap, never by value.
struct Piece {
    std::array<GrooveState, kMaxPassages> passages{};
    std::array<PieceEntry, kMaxPieceEntries> entries{};
    int passageCount = 0;
    int entryCount = 0;
    double lengthPpq = 0.0;
};

} // namespace poly
