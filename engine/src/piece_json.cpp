// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2024-2026 Jim Kennedy
#include "poly/piece_json.h"

#include <cstddef>
#include <cstdio>
#include <string>

#include "poly/types.h"

namespace poly {

namespace {

// Twelve digits show any length a document can write, and hide the rounding of thirds.
std::string number(double value) {
    char text[32];
    std::snprintf(text, sizeof(text), "%.12g", value);
    return text;
}

// `count` items from `item(i)`, in brackets.
template <typename ItemFn> std::string list(int count, ItemFn&& item) {
    std::string js = "[";
    for (int i = 0; i < count; ++i) {
        if (i > 0)
            js += ',';
        js += item(static_cast<size_t>(i));
    }
    return js + "]";
}

std::string laneJson(const LaneConfig& lane, size_t index) {
    const int steps = lane.cycle.steps;
    return "{\"lane\":" + std::to_string(index) + ",\"subdivision\":" + std::to_string(lane.cycle.subdivision) +
           ",\"pattern\":" + list(steps, [&](size_t i) { return std::string(lane.fixedPattern[i] ? "1" : "0"); }) +
           ",\"accents\":" +
           list(steps,
                [&](size_t i) {
                    const float accent = lane.accents.steps[i];
                    char text[16]; // four digits tell the accent levels apart
                    std::snprintf(text, sizeof(text), "%.4g", static_cast<double>(accent));
                    return std::string(accent > 0.0f ? text : "0");
                }) +
           "}";
}

std::string passageJson(const GrooveState& passage, const std::string& name, double barPpq) {
    std::string lanes;
    for (int i = 0; i < passage.activeLaneCount; ++i) {
        const auto index = static_cast<size_t>(i);
        if (passage.lanes[index].active)
            lanes += (lanes.empty() ? "" : ",") + laneJson(passage.lanes[index], index);
    }
    return "{\"name\":" + escapeJsonString(name) + ",\"barPpq\":" + number(barPpq) + ",\"lanes\":[" + lanes + "]}";
}

} // namespace

std::string escapeJsonString(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 2);
    out += '"';
    for (char c : s) {
        switch (c) {
        case '"':
            out += "\\\"";
            break;
        case '\\':
            out += "\\\\";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\r':
            out += "\\r";
            break;
        case '\t':
            out += "\\t";
            break;
        default:
            if (static_cast<unsigned char>(c) < 0x20) {
                char code[8];
                std::snprintf(code, sizeof(code), "\\u%04x", static_cast<unsigned>(static_cast<unsigned char>(c)));
                out += code;
            } else {
                out += c;
            }
        }
    }
    out += '"';
    return out;
}

std::string pieceToJson(const LoadedPiece& held, const std::string& label) {
    if (!held.piece)
        return "null";
    const Piece& piece = *held.piece;
    int lanes = 0;
    while (lanes < kMaxLanes && !held.laneNames[static_cast<size_t>(lanes)].empty())
        ++lanes;
    return "{\"label\":" + escapeJsonString(label) + ",\"lengthPpq\":" + number(piece.lengthPpq) +
           ",\"laneNames\":" + list(lanes, [&](size_t i) { return escapeJsonString(held.laneNames[i]); }) +
           // A lane has the same note in every passage.
           ",\"laneNotes\":" +
           list(lanes, [&](size_t i) { return std::to_string(piece.passages[0].lanes[i].midiNote); }) +
           ",\"passages\":" +
           list(piece.passageCount,
                [&](size_t i) {
                    return passageJson(piece.passages[i], i < held.passageNames.size() ? held.passageNames[i] : "",
                                       i < held.passageBarPpq.size() ? held.passageBarPpq[i] : 0.0);
                }) +
           ",\"entries\":" +
           list(piece.entryCount,
                [&](size_t i) {
                    const PieceEntry& entry = piece.entries[i];
                    return "{\"passage\":" + std::to_string(entry.passage) +
                           ",\"lengthPpq\":" + number(entry.lengthPpq) + "}";
                }) +
           "}";
}

std::string piecePositionToJson(const PiecePosition& position) {
    const char* where = position.where == PiecePosition::Where::Playing ? "playing"
                        : position.where == PiecePosition::Where::Ended ? "ended"
                                                                        : "before";
    return std::string("{\"where\":\"") + where + "\",\"entry\":" + std::to_string(position.entry) +
           ",\"pass\":" + std::to_string(position.pass) + ",\"ppq\":" + number(position.ppq) + "}";
}

} // namespace poly
