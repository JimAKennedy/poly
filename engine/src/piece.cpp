// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2024-2026 Jim Kennedy
#include "poly/piece.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

#include "poly/engine.h"

namespace poly {

bool canSound(const GrooveState& passage) {
    for (int lane = 0; lane < passage.activeLaneCount; ++lane)
        if (passage.lanes[static_cast<size_t>(lane)].active)
            return true;
    return false;
}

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

// Whether anything in the piece can sound. A piece that can is at least a sixteenth note
// long; one of silence alone can be so short that a block holds billions of repeats.
bool canSound(const Piece& piece) {
    for (int i = 0; i < piece.entryCount; ++i)
        if (canSound(piece.passages[static_cast<size_t>(piece.entries[static_cast<size_t>(i)].passage)]))
            return true;
    return false;
}

} // namespace

void renderPiece(const TransportContext& tc, const Piece& piece, const PiecePlayback& playback, NoteEventBuffer& out) {
    out.clear();
    if (!tc.playing || tc.ppqEnd <= tc.ppqStart || !canSound(piece))
        return;
    const double start = playback.startPpq();
    int64_t firstPass = 0;
    int64_t lastPass = 0;
    if (playback.repeat) {
        const auto passAt = [&](double ppq) {
            return std::max<int64_t>(0, static_cast<int64_t>(std::floor((ppq - start) / piece.lengthPpq)));
        };
        firstPass = passAt(tc.ppqStart - kEdge);
        lastPass = passAt(tc.ppqEnd + kEdge);
    }
    NoteEventBuffer notes;
    for (int64_t pass = firstPass; pass <= lastPass; ++pass) {
        // Multiplied and never added up, so the thousandth pass starts as exactly as the first.
        const double passStart = start + static_cast<double>(pass) * piece.lengthPpq;
        for (int i = 0; i < piece.entryCount; ++i) {
            const PieceEntry& entry = piece.entries[static_cast<size_t>(i)];
            renderEntry(tc, piece.passages[static_cast<size_t>(entry.passage)], passStart + entry.startPpq,
                        entry.lengthPpq, notes, out);
        }
    }
}

} // namespace poly
