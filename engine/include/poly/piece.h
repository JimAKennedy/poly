// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2024-2026 Jim Kennedy
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>

#include "poly/types.h"

// A piece: grooves played one after another, each for an exact length. groove-spec calls
// this an arrangement of passages, and groove_spec.h loads one.
namespace poly {

inline constexpr int kMaxPassages = 8;
inline constexpr int kMaxPieceEntries = 64;
inline constexpr int kMaxPieceWholeNotes = 4096;
inline constexpr int kMaxPieceStartBar = 9999;
// An entry that can sound lasts at least one pulse of a lane, a sixteenth note or more. A
// repeating piece could otherwise start any number of times in one audio block.
inline constexpr double kMinSoundingEntryPpq = 0.25;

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

// How a piece is played.
struct PiecePlayback {
    int startBar = 1;    // the bar of the song it starts at, counted from 1
    double barPpq = 4.0; // the length of a bar when that was chosen, in quarter notes
    bool repeat = false; // start again at the end

    // Where the piece starts. It is fixed when a person chooses the bar: a host tells a
    // plugin the time signature of the moment and not those before it, so counting bars
    // again during a song could move the piece while it plays.
    double startPpq() const { return static_cast<double>(std::max(startBar, 1) - 1) * barPpq; }
};

// What a person sets about pieces. It is kept apart from the piece, so that the state
// copied in every audio block stays small.
struct PieceSettings {
    bool chosen = false; // the piece plays, and not the scenes; without a piece the scenes do
    PiecePlayback playback{};
};

// Whether a passage has a lane to play.
bool canSound(const GrooveState& passage);

// The notes of a piece in one audio block, at song positions. They follow from the
// arguments alone, so it does not matter where playback started or how long blocks are.
// Safe on the audio thread. Use this wherever a piece is heard, drawn from or exported,
// so that its position is worked out in one place.
void renderPiece(const TransportContext& tc, const Piece& piece, const PiecePlayback& playback, NoteEventBuffer& out);

// Where a piece is at one song position, for showing it. It agrees with renderPiece(): a
// note is in the entry, and the pass, that this gives for the note's own position.
struct PiecePosition {
    enum class Where { Before, Playing, Ended };
    Where where = Where::Before; // before its start, or after its end when it does not repeat
    int entry = 0;               // the first before the start, the last after the end
    int64_t pass = 0;            // how often it has started again
    double ppq = 0.0;            // from the start of the entry, in quarter notes
};
PiecePosition piecePositionAt(const Piece& piece, const PiecePlayback& playback, double songPpq);

} // namespace poly
