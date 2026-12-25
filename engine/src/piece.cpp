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

// Where an entry starts in the song. Multiplied and never added up, so the thousandth pass
// starts as exactly as the first.
double entryStart(const Piece& piece, const PiecePlayback& playback, int64_t pass, int entry) {
    const double passStart = playback.startPpq() + static_cast<double>(pass) * piece.lengthPpq;
    return passStart + piece.entries[static_cast<size_t>(entry)].startPpq;
}

// Which pass a song position is in, to within one at its edges.
int64_t passNear(const Piece& piece, const PiecePlayback& playback, double songPpq) {
    if (!playback.repeat)
        return 0;
    const double passes = std::floor((songPpq - playback.startPpq()) / piece.lengthPpq);
    return static_cast<int64_t>(std::clamp(passes, 0.0, 9e15)); // what a double counts exactly
}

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
    const int64_t firstPass = passNear(piece, playback, tc.ppqStart - kEdge);
    const int64_t lastPass = passNear(piece, playback, tc.ppqEnd + kEdge);
    NoteEventBuffer notes;
    for (int64_t pass = firstPass; pass <= lastPass; ++pass) {
        for (int i = 0; i < piece.entryCount; ++i) {
            const PieceEntry& entry = piece.entries[static_cast<size_t>(i)];
            renderEntry(tc, piece.passages[static_cast<size_t>(entry.passage)], entryStart(piece, playback, pass, i),
                        entry.lengthPpq, notes, out);
        }
    }
}

PiecePosition piecePositionAt(const Piece& piece, const PiecePlayback& playback, double songPpq) {
    PiecePosition position;
    // Written so that a position that is not a number counts as before the start.
    if (piece.entryCount < 1 || !(songPpq >= entryStart(piece, playback, 0, 0)))
        return position;
    if (!playback.repeat && songPpq >= playback.startPpq() + piece.lengthPpq) {
        position.where = PiecePosition::Where::Ended;
        position.entry = piece.entryCount - 1;
        position.ppq = piece.entries[static_cast<size_t>(position.entry)].lengthPpq;
        return position;
    }
    position.where = PiecePosition::Where::Playing;
    position.pass = passNear(piece, playback, songPpq);
    if (position.pass > 0 && entryStart(piece, playback, position.pass, 0) > songPpq)
        --position.pass;
    else if (playback.repeat && entryStart(piece, playback, position.pass + 1, 0) <= songPpq)
        ++position.pass;
    while (position.entry + 1 < piece.entryCount &&
           entryStart(piece, playback, position.pass, position.entry + 1) <= songPpq)
        ++position.entry;
    position.ppq = songPpq - entryStart(piece, playback, position.pass, position.entry);
    return position;
}

} // namespace poly
