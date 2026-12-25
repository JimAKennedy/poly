// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2024-2026 Jim Kennedy

// groove-spec-v2 M002/S02. What a piece plays at a song position follows from that position:
// not from where playback started, the size of the audio blocks, or what played before.
// That it plays the right notes is in groove_spec_conformance_tests.cpp.
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <memory>
#include <ostream>
#include <random>
#include <string>
#include <tuple>
#include <variant>
#include <vector>

#include <gtest/gtest.h>

#include "poly/groove_spec.h"
#include "poly/piece.h"
#include "poly/types.h"

namespace {

std::unique_ptr<poly::Piece> pieceOf(const std::string& rest) {
    auto result = poly::loadGroovePiece(R"({"schemaVersion":2,)" + rest + "}");
    if (auto* loaded = std::get_if<poly::LoadedPiece>(&result))
        return std::make_unique<poly::Piece>(*loaded->piece);
    ADD_FAILURE() << std::get<std::vector<poly::SpecRefusal>>(result).front().reason;
    return std::make_unique<poly::Piece>();
}

// The README's piece in small: A for 2 bars, B for 3, A for 1.
std::unique_ptr<poly::Piece> twoPassages() {
    return pieceOf(R"("ensemble":{"lanes":{"kick":{"pulse":"1/16"},"hat":{"pulse":"1/8"}}},"meter":"4/4",
      "passages":{
        "A":{"statements":[{"play":{"lane":"kick","pattern":{"euclid":[4,16]}}},
                           {"play":{"lane":"hat","pattern":{"euclid":[8,8]},"accent":{"meter":"bar"}}}]},
        "B":{"statements":[{"play":{"lane":"kick","pattern":{"euclid":[7,16]}}}]}},
      "arrangement":[{"passage":"A","bars":2},{"passage":"B","bars":3},{"passage":"A","bars":1}])");
}

// 7/8 between 4/4, so that the piece is 23/8 long and ends off the bar.
std::unique_ptr<poly::Piece> sevenAmongFour() {
    return pieceOf(R"("ensemble":{"lanes":{"bell":{"pulse":"1/8"},"kick":{"pulse":"1/16"}}},
      "passages":{
        "four":{"statements":[{"play":{"lane":"bell","pattern":{"euclid":[8,8]}}},
                              {"play":{"lane":"kick","pattern":{"euclid":[5,16]}}}]},
        "seven":{"statements":[{"play":{"lane":"bell","pattern":{"euclid":[4,7]}}}]}},
      "arrangement":[{"passage":"four","pulses":8,"of":"bell"},{"passage":"seven","pulses":7,"of":"bell"},
                     {"passage":"four","pulses":8,"of":"bell"}])");
}

// A silent passage in thirds of a beat, so that times after it are not exact in binary.
std::unique_ptr<poly::Piece> afterThirds() {
    return pieceOf(R"("ensemble":{"lanes":{"kick":{"pulse":"1/16"}}},
      "passages":{
        "rest":{"meter":{"pulse":"1/12","groups":[2,2,3]},"statements":[]},
        "play":{"statements":[{"play":{"lane":"kick","pattern":{"euclid":[16,16]}}}]}},
      "arrangement":[{"passage":"play","pulses":3,"of":"kick"},{"passage":"rest","bars":1},
                     {"passage":"play","pulses":5,"of":"kick"},{"passage":"rest","bars":2}])");
}

struct Note {
    double at = 0.0;
    int lane = 0;
    float velocity = 0.0f;
    double duration = 0.0;
};
bool operator<(const Note& a, const Note& b) {
    return std::tie(a.at, a.lane) < std::tie(b.at, b.lane);
}
bool operator==(const Note& a, const Note& b) {
    return std::tie(a.at, a.lane, a.velocity, a.duration) == std::tie(b.at, b.lane, b.velocity, b.duration);
}
void PrintTo(const Note& note, std::ostream* out) {
    *out << "lane " << note.lane << " at " << note.at << " velocity " << note.velocity;
}

// Adds the notes of one block, and expects each to lie in it.
void renderBlock(const poly::Piece& piece, const poly::PiecePlayback& playback, double from, double to,
                 std::vector<Note>& notes, int16_t numerator = 4, int16_t denominator = 4) {
    poly::NoteEventBuffer buffer;
    poly::TransportContext transport{};
    transport.ppqStart = from;
    transport.ppqEnd = to;
    transport.playing = true;
    transport.timeSigNumerator = numerator;
    transport.timeSigDenominator = denominator;
    poly::renderPiece(transport, piece, playback, buffer);
    EXPECT_EQ(buffer.droppedCount, 0u);
    for (size_t i = 0; i < buffer.count; ++i) {
        const auto& event = buffer.events[i];
        EXPECT_GE(event.ppqPosition, from);
        EXPECT_LT(event.ppqPosition, to);
        notes.push_back({event.ppqPosition, event.laneIndex, event.velocity, event.duration});
    }
}

// The notes from one position to another, in blocks of an eighth note, in time order.
std::vector<Note> onePass(const poly::Piece& piece, const poly::PiecePlayback& playback, double from, double to) {
    std::vector<Note> notes;
    for (double at = from; at < to; at += 0.5)
        renderBlock(piece, playback, at, std::min(to, at + 0.5), notes);
    std::sort(notes.begin(), notes.end());
    return notes;
}

std::vector<Note> between(const std::vector<Note>& notes, double from, double to) {
    std::vector<Note> found;
    std::copy_if(notes.begin(), notes.end(), std::back_inserter(found),
                 [&](const Note& note) { return note.at >= from && note.at < to; });
    return found;
}

poly::PiecePlayback playback(int bar, double barPpq, bool repeat) {
    poly::PiecePlayback made;
    made.startBar = bar;
    made.barPpq = barPpq;
    made.repeat = repeat;
    return made;
}

} // namespace

// GV10. Playback starts anywhere, jumps, and goes on in blocks of any size.
TEST(PieceRender, AnyBlocksFromAnywhereGiveTheNotesOfOnePass) {
    std::mt19937 random(20261224);
    constexpr double kEnd = 80.0;
    const std::array<double, 3> longestBlocks = {0.05, 0.6, 5.0}; // from about a thousandth of a beat
    std::uniform_real_distribution<double> position(-4.0, kEnd - 8.0);
    for (const auto& piece : {twoPassages(), sevenAmongFour(), afterThirds()}) {
        for (const bool repeat : {false, true}) {
            for (const auto& play : {playback(1, 4.0, repeat), playback(3, 3.5, repeat)}) {
                const auto whole = onePass(*piece, play, -4.0, kEnd);
                ASSERT_FALSE(whole.empty());
                for (size_t run = 0; run < 60; ++run) {
                    // Half the runs start on an entry's very edge, and one block in four ends
                    // on a note or just past it, where rounding could lose it or play it twice.
                    const auto& entry = piece->entries[run % static_cast<size_t>(piece->entryCount)];
                    const double from = run % 2 == 0 ? position(random) : play.startPpq() + entry.startPpq;
                    const double to = std::min(kEnd, from + 8.0);
                    const double longest = longestBlocks[random() % longestBlocks.size()];
                    std::uniform_real_distribution<double> size(longest / 50.0, longest);
                    std::vector<Note> notes;
                    for (double at = from; at < to;) {
                        double next = std::min(to, at + size(random));
                        const auto after = std::upper_bound(whole.begin(), whole.end(), at,
                                                            [](double ppq, const Note& note) { return ppq < note.at; });
                        if (random() % 4 == 0 && after != whole.end())
                            next = std::min(to, random() % 2 == 0 ? after->at : std::nextafter(after->at, kEnd));
                        renderBlock(*piece, play, at, next, notes);
                        at = next;
                    }
                    std::sort(notes.begin(), notes.end());
                    ASSERT_EQ(notes, between(whole, from, to)) << "from " << from << " in blocks to " << longest;
                }
            }
        }
    }
}

// GV11.
TEST(PieceRender, StartsAtTheChosenBar) {
    const auto piece = twoPassages();
    const auto fromBarOne = onePass(*piece, playback(1, 4.0, false), 0.0, 40.0);
    ASSERT_EQ(fromBarOne.front().at, 0.0);
    for (const double bar : {4.0, 3.5}) {
        const auto play = playback(3, bar, false);
        EXPECT_TRUE(onePass(*piece, play, -8.0, 2 * bar).empty());
        auto moved = onePass(*piece, play, 2 * bar, 2 * bar + 40.0);
        for (auto& note : moved)
            note.at -= 2 * bar;
        EXPECT_EQ(moved, fromBarOne);
    }
}

TEST(PieceRender, StaysPutWhenTheTimeSignatureChanges) {
    const auto piece = twoPassages();
    const auto play = playback(3, 4.0, false);
    std::vector<Note> inFour;
    std::vector<Note> inSeven;
    for (double at = 0.0; at < 40.0; at += 0.5) {
        renderBlock(*piece, play, at, at + 0.5, inFour);
        renderBlock(*piece, play, at, at + 0.5, inSeven, 7, 8);
    }
    EXPECT_FALSE(inFour.empty());
    EXPECT_EQ(inSeven, inFour);
}

// GV12.
TEST(PieceRender, IsSilentAfterItsEnd) {
    const auto piece = sevenAmongFour();
    ASSERT_EQ(piece->lengthPpq, 11.5);
    const auto notes = onePass(*piece, playback(1, 4.0, false), 0.0, 200.0);
    ASSERT_FALSE(notes.empty());
    EXPECT_LT(notes.back().at, 11.5);
}

TEST(PieceRender, RepeatsFromExactlyWhereItEnds) {
    const auto piece = sevenAmongFour();
    const auto play = playback(3, 4.0, true);
    const auto once = onePass(*piece, playback(3, 4.0, false), 0.0, 40.0);
    for (const int cycle : {0, 1, 2, 1000}) {
        const double by = cycle * 11.5;
        auto notes = onePass(*piece, play, 8.0 + by, 8.0 + by + 11.5);
        for (auto& note : notes)
            note.at -= by;
        EXPECT_EQ(notes, once) << cycle;
    }
    EXPECT_TRUE(onePass(*piece, play, 0.0, 8.0).empty()); // it does not repeat backwards
}

// Every note a piece starts ends inside its own entry, so a host never carries one over an
// edge, or past the end.
TEST(PieceRender, NotesEndInsideTheirEntry) {
    for (const auto& piece : {twoPassages(), sevenAmongFour(), afterThirds()}) {
        const auto notes = onePass(*piece, {}, 0.0, piece->lengthPpq);
        size_t checked = 0;
        for (int i = 0; i < piece->entryCount; ++i) {
            const auto& entry = piece->entries[static_cast<size_t>(i)];
            const double end = entry.startPpq + entry.lengthPpq;
            for (const auto& note : between(notes, entry.startPpq, end)) {
                EXPECT_GT(note.duration, 0.0);
                EXPECT_LE(note.at + note.duration, end);
                ++checked;
            }
        }
        EXPECT_EQ(checked, notes.size());
    }
}

// A bar of a silent passage can be far shorter than a sample, and there can be billions of
// repeats in a block. The audio thread must not visit them.
TEST(PieceRender, SilenceOnRepeatTakesNoTime) {
    const auto piece = pieceOf(R"("ensemble":{"lanes":{}},
      "passages":{"rest":{"meter":{"pulse":"1/1000000000","groups":[1]},"statements":[]}},
      "arrangement":[{"passage":"rest","bars":1}])");
    ASSERT_LT(piece->lengthPpq, 1e-8);
    std::vector<Note> notes;
    const auto began = std::chrono::steady_clock::now();
    renderBlock(*piece, playback(1, 4.0, true), 0.0, 4.0, notes);
    EXPECT_LT(std::chrono::steady_clock::now() - began, std::chrono::seconds(1)); // microseconds, or many seconds
    EXPECT_TRUE(notes.empty());
}

// groove-spec-v2 M003/S02 (GV21). What a person is shown agrees with what they hear.
TEST(PiecePosition, EveryNoteIsInTheEntryItSays) {
    for (const auto& piece : {twoPassages(), sevenAmongFour(), afterThirds()}) {
        for (const auto& play : {playback(1, 4.0, false), playback(3, 3.5, false), playback(1, 4.0, true),
                                 playback(3, 3.5, true), playback(2, 1.0 / 3.0, true)}) {
            const auto notes = onePass(*piece, play, 0.0, 200.0);
            ASSERT_GT(notes.size(), 5u);
            for (const auto& note : notes) {
                const auto position = poly::piecePositionAt(*piece, play, note.at);
                ASSERT_EQ(position.where, poly::PiecePosition::Where::Playing) << note.at;
                const auto& entry = piece->entries[static_cast<size_t>(position.entry)];
                const auto& lane =
                    piece->passages[static_cast<size_t>(entry.passage)].lanes[static_cast<size_t>(note.lane)];
                EXPECT_TRUE(lane.active) << note.at;
                const double steps = position.ppq * lane.cycle.subdivision / 4.0;
                EXPECT_NEAR(steps, std::round(steps), 1e-6) << note.at;
                const auto step = static_cast<size_t>(std::lround(steps) % lane.cycle.steps);
                EXPECT_TRUE(lane.fixedPattern[step]) << "a note at " << note.at << " on step " << step;
                EXPECT_LT(position.ppq, entry.lengthPpq);
            }
        }
    }
}

TEST(PiecePosition, EachEntryStartsOnItsEdgeInEveryPass) {
    for (const auto& piece : {twoPassages(), sevenAmongFour(), afterThirds()}) {
        const auto play = playback(3, 3.5, true);
        for (const int64_t pass : {int64_t{0}, int64_t{1}, int64_t{7}, int64_t{100000}}) {
            for (int i = 0; i < piece->entryCount; ++i) {
                const double edge = 7.0 + static_cast<double>(pass) * piece->lengthPpq +
                                    piece->entries[static_cast<size_t>(i)].startPpq;
                const auto after = poly::piecePositionAt(*piece, play, edge);
                EXPECT_EQ(after.entry, i) << "pass " << pass;
                EXPECT_EQ(after.pass, pass) << "entry " << i;
                EXPECT_EQ(after.ppq, 0.0);
                const auto before = poly::piecePositionAt(*piece, play, edge - 0.001);
                if (pass == 0 && i == 0) {
                    EXPECT_EQ(before.where, poly::PiecePosition::Where::Before);
                    continue;
                }
                EXPECT_EQ(before.entry, i > 0 ? i - 1 : piece->entryCount - 1);
                EXPECT_EQ(before.pass, i > 0 ? pass : pass - 1);
                EXPECT_NEAR(before.ppq, piece->entries[static_cast<size_t>(before.entry)].lengthPpq - 0.001, 1e-6);
            }
        }
    }
}

TEST(PiecePosition, SaysWhenAPieceHasNotStartedAndWhenItHasEnded) {
    using Where = poly::PiecePosition::Where;
    const auto piece = twoPassages(); // 24 quarter notes
    const auto once = playback(3, 4.0, false);
    for (const double at : {-1000.0, 0.0, 7.999, std::nan("")}) {
        const auto position = poly::piecePositionAt(*piece, once, at);
        EXPECT_EQ(position.where, Where::Before) << at;
        EXPECT_EQ(position.entry, 0);
    }
    EXPECT_EQ(poly::piecePositionAt(*piece, once, 8.0).where, Where::Playing);
    EXPECT_EQ(poly::piecePositionAt(*piece, once, 31.999).entry, 2);
    for (const double at : {32.0, 1e300}) {
        const auto position = poly::piecePositionAt(*piece, once, at);
        EXPECT_EQ(position.where, Where::Ended) << at;
        EXPECT_EQ(position.entry, 2);
        EXPECT_EQ(position.ppq, 4.0);
    }
    const auto again = poly::piecePositionAt(*piece, playback(3, 4.0, true), 32.0);
    EXPECT_EQ(again.where, Where::Playing);
    EXPECT_EQ(again.pass, 1);
    EXPECT_EQ(poly::piecePositionAt(*piece, playback(3, 4.0, true), 1e300).where, Where::Playing);
    EXPECT_EQ(poly::piecePositionAt(*std::make_unique<poly::Piece>(), once, 9.0).where, Where::Before);
}
