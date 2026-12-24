// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2024-2026 Jim Kennedy
#include "poly/piece.h"

#include <algorithm>
#include <cstddef>

#include "poly/engine.h"

namespace poly {

namespace {

// Moving a time between the song and an entry can round it. The entry is asked for this
// much more than the block, in quarter notes, and the song's own time then decides.
constexpr double kEdge = 1e-6;

// Adds the notes of one entry that fall in the block. `start` is where it starts in the song.
void renderEntry(const TransportContext& tc, const GrooveState& passage, double start, double length,
                 NoteEventBuffer& notes, NoteEventBuffer& out) {
    // The passage plays from its own pulse 0, and nothing of it sounds past its length.
    TransportContext local = tc;
    local.ppqStart = std::max(0.0, tc.ppqStart - start - kEdge);
    local.ppqEnd = std::min(length, tc.ppqEnd - start + kEdge);
    if (local.ppqStart >= local.ppqEnd)
        return;
    Engine{}.renderRange(local, passage, notes);
    out.droppedCount += notes.droppedCount;
    for (size_t i = 0; i < notes.count; ++i) {
        NoteEvent note = notes.events[i];
        note.ppqPosition += start;
        // A note has one position in the song, so it is in one block and no other.
        if (note.ppqPosition >= tc.ppqStart && note.ppqPosition < tc.ppqEnd)
            out.push(note);
    }
}

} // namespace

void renderPiece(const TransportContext& tc, const Piece& piece, const PiecePlayback&, NoteEventBuffer& out) {
    out.clear();
    if (!tc.playing || tc.ppqEnd <= tc.ppqStart)
        return;
    NoteEventBuffer notes;
    for (int i = 0; i < piece.entryCount; ++i) {
        const PieceEntry& entry = piece.entries[static_cast<size_t>(i)];
        renderEntry(tc, piece.passages[static_cast<size_t>(entry.passage)], entry.startPpq, entry.lengthPpq, notes,
                    out);
    }
}

} // namespace poly
