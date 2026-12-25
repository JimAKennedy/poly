// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2024-2026 Jim Kennedy
#pragma once

#include <cstddef>
#include <cstdint>

#include "poly/piece.h"
#include "poly/sanitize.h"
#include "poly/scene.h"
#include "poly/state_io_envelope.h"
#include "poly/state_io_read_lane.h"
#include "poly/state_io_write_lane.h"
#include "poly/types.h"

// M049 S08 (E9): all supporting headers included at the top. Previously the
// envelope helpers were defined inline here and the lane headers were included
// mid-file between a namespace-close/reopen — that inclusion-order dependency
// made the lane headers unusable in isolation. state_io_envelope.h now owns
// the envelope helpers + kCurrentStateVersion, and the lane headers include
// it directly.

namespace poly {

template <typename WriteFn>
[[nodiscard]] bool writeGrooveStateBody(WriteFn&& write, const GrooveState& state,
                                        int32_t bodyVersion = kCurrentStateVersion) {
    if (!write(&state.activeLaneCount, sizeof(state.activeLaneCount)))
        return false;
    if (!write(&state.seed, sizeof(state.seed)))
        return false;
    if (!write(&state.macros, sizeof(state.macros)))
        return false;

    for (int i = 0; i < kMaxLanes; ++i) {
        if (!writeLaneConfig(write, state.lanes[static_cast<size_t>(i)], bodyVersion))
            return false;
    }

    if (!write(&state.globalEnvelopeCount, sizeof(state.globalEnvelopeCount)))
        return false;
    for (int e = 0; e < kMaxGlobalEnvelopes; ++e) {
        if (!writeEnvelope(write, state.globalEnvelopes[static_cast<size_t>(e)], bodyVersion))
            return false;
    }

    if (bodyVersion >= 4) {
        if (!write(&state.globalDensityCeiling, sizeof(state.globalDensityCeiling)))
            return false;
    }

    return true;
}

// --- Internal body-only read (version-aware, no version header) ---

template <typename ReadFn> [[nodiscard]] bool readGrooveStateBody(ReadFn&& read, GrooveState& state, int32_t version) {
    if (!read(&state.activeLaneCount, sizeof(state.activeLaneCount)))
        return false;
    if (!read(&state.seed, sizeof(state.seed)))
        return false;
    if (!read(&state.macros, sizeof(state.macros)))
        return false;

    for (int i = 0; i < kMaxLanes; ++i) {
        if (!readLaneConfig(read, state.lanes[static_cast<size_t>(i)], version))
            return false;
    }

    if (!read(&state.globalEnvelopeCount, sizeof(state.globalEnvelopeCount)))
        return false;
    for (int e = 0; e < kMaxGlobalEnvelopes; ++e) {
        if (!readEnvelope(read, state.globalEnvelopes[static_cast<size_t>(e)], version))
            return false;
    }

    if (version >= 4) {
        if (!read(&state.globalDensityCeiling, sizeof(state.globalDensityCeiling)))
            return false;
    }

    return true;
}

// --- Public: single GrooveState (for engine-layer tests) ---

template <typename WriteFn> [[nodiscard]] bool writeGrooveState(WriteFn&& write, const GrooveState& state) {
    int32_t version = kCurrentStateVersion;
    if (!write(&version, sizeof(version)))
        return false;
    return writeGrooveStateBody(write, state);
}

template <typename ReadFn> [[nodiscard]] bool readGrooveState(ReadFn&& read, GrooveState& state) {
    int32_t version = 0;
    if (!read(&version, sizeof(version)))
        return false;
    if (version < 1 || version > kCurrentStateVersion)
        return false;
    if (!readGrooveStateBody(read, state, version))
        return false;
    sanitizeGrooveState(state);
    return true;
}

// --- A piece and its settings (v23), at the end of a SceneState ---

// Writes only the passages and entries in use. A null piece is a count of 0.
template <typename WriteFn>
[[nodiscard]] bool writePiece(WriteFn&& write, const PieceSettings& settings, const Piece* piece) {
    const uint8_t chosen = settings.chosen ? 1 : 0;
    const uint8_t repeat = settings.playback.repeat ? 1 : 0;
    const int32_t startBar = settings.playback.startBar;
    if (!write(&chosen, sizeof(chosen)) || !write(&startBar, sizeof(startBar)) ||
        !write(&settings.playback.barPpq, sizeof(settings.playback.barPpq)) || !write(&repeat, sizeof(repeat)))
        return false;
    const int32_t passageCount = piece ? piece->passageCount : 0;
    if (!write(&passageCount, sizeof(passageCount)))
        return false;
    if (!piece)
        return true;
    const int32_t entryCount = piece->entryCount;
    if (!write(&entryCount, sizeof(entryCount)))
        return false;
    for (int32_t p = 0; p < passageCount; ++p) {
        if (!writeGrooveStateBody(write, piece->passages[static_cast<size_t>(p)], kCurrentStateVersion))
            return false;
    }
    for (int32_t i = 0; i < entryCount; ++i) {
        const PieceEntry& entry = piece->entries[static_cast<size_t>(i)];
        const int32_t passage = entry.passage;
        if (!write(&passage, sizeof(passage)) || !write(&entry.lengthPpq, sizeof(entry.lengthPpq)))
            return false;
    }
    return true;
}

template <typename ReadFn> [[nodiscard]] bool readPieceSettings(ReadFn&& read, PieceSettings& settings) {
    uint8_t chosen = 0;
    uint8_t repeat = 0;
    int32_t startBar = 1;
    double barPpq = 4.0;
    if (!read(&chosen, sizeof(chosen)) || !read(&startBar, sizeof(startBar)) || !read(&barPpq, sizeof(barPpq)) ||
        !read(&repeat, sizeof(repeat)))
        return false;
    settings = {chosen != 0, {startBar, barPpq, repeat != 0}};
    return true;
}

// Reads the piece into `piece`. False when there is none, or it is damaged or cut short.
template <typename ReadFn> [[nodiscard]] bool readPiece(ReadFn&& read, Piece& piece, int32_t version) {
    int32_t passageCount = 0;
    int32_t entryCount = 0;
    if (!read(&passageCount, sizeof(passageCount)) || passageCount < 1 || passageCount > kMaxPassages ||
        !read(&entryCount, sizeof(entryCount)) || entryCount < 1 || entryCount > kMaxPieceEntries)
        return false;
    piece.passageCount = passageCount;
    piece.entryCount = entryCount;
    for (int32_t p = 0; p < passageCount; ++p) {
        if (!readGrooveStateBody(read, piece.passages[static_cast<size_t>(p)], version))
            return false;
    }
    for (int32_t i = 0; i < entryCount; ++i) {
        PieceEntry& entry = piece.entries[static_cast<size_t>(i)];
        int32_t passage = 0;
        if (!read(&passage, sizeof(passage)) || !read(&entry.lengthPpq, sizeof(entry.lengthPpq)))
            return false;
        entry.passage = passage;
    }
    return sanitizePiece(piece);
}

// --- Public: SceneState (v3 format, used by processor/controller) ---

// bodyVersion defaults to the current version for production callers. Tests pass
// an older version to forge a historical-format fixture: the version stamp and
// every lane/envelope body are emitted exactly as that version's writer would,
// so a genuine pre-v17 blob omits the fillEveryNBars byte (v17) entirely rather
// than writing current-format bytes under an old stamp (which would misalign the
// reader now that the wire formats differ).
template <typename WriteFn>
[[nodiscard]] bool writeSceneState(WriteFn&& write, const SceneState& scene, int32_t bodyVersion = kCurrentStateVersion,
                                   const Piece* piece = nullptr) {
    if (!write(&bodyVersion, sizeof(bodyVersion)))
        return false;
    if (!writeGrooveStateBody(write, scene.sceneA, bodyVersion))
        return false;
    if (!writeGrooveStateBody(write, scene.sceneB, bodyVersion))
        return false;
    auto select = static_cast<uint8_t>(scene.select);
    if (!write(&select, sizeof(select)))
        return false;
    if (!write(&scene.morphAmount, sizeof(scene.morphAmount)))
        return false;
    for (int i = 0; i < 128; ++i) {
        if (!write(&scene.noteMap.map[static_cast<size_t>(i)], sizeof(int16_t)))
            return false;
    }

    uint8_t chainEnabled = scene.chain.enabled ? 1 : 0;
    if (!write(&chainEnabled, sizeof(chainEnabled)))
        return false;
    if (!write(&scene.chain.entryCount, sizeof(scene.chain.entryCount)))
        return false;
    auto chainMode = static_cast<uint8_t>(scene.chain.mode);
    if (!write(&chainMode, sizeof(chainMode)))
        return false;
    for (int i = 0; i < kMaxChainEntries; ++i) {
        auto entryScene = static_cast<uint8_t>(scene.chain.entries[static_cast<size_t>(i)].scene);
        if (!write(&entryScene, sizeof(entryScene)))
            return false;
        if (!write(&scene.chain.entries[static_cast<size_t>(i)].bars, sizeof(int)))
            return false;
    }

    return bodyVersion < kPieceStateVersion || writePiece(write, scene.piece, piece);
}

// `piece` receives the piece, or passageCount 0 when the state has none. One that is
// damaged is dropped, and the scenes still load. Without it, the piece is left unread.
template <typename ReadFn> [[nodiscard]] bool readSceneState(ReadFn&& read, SceneState& scene, Piece* piece = nullptr) {
    if (piece)
        piece->passageCount = piece->entryCount = 0;
    int32_t version = 0;
    if (!read(&version, sizeof(version)))
        return false;
    if (version < 1 || version > kCurrentStateVersion)
        return false;

    if (version <= 2) {
        if (!readGrooveStateBody(read, scene.sceneA, version))
            return false;
        scene.sceneB = scene.sceneA;
        scene.select = SceneSelect::A;
        scene.morphAmount = 0.0f;
    } else {
        int32_t bodyVersion = (version == 3) ? 2 : version;
        if (!readGrooveStateBody(read, scene.sceneA, bodyVersion))
            return false;
        if (!readGrooveStateBody(read, scene.sceneB, bodyVersion))
            return false;
        uint8_t select = 0;
        if (!read(&select, sizeof(select)))
            return false;
        scene.select = static_cast<SceneSelect>(select);
        if (!read(&scene.morphAmount, sizeof(scene.morphAmount)))
            return false;
    }
    if (version >= 11) {
        for (int i = 0; i < 128; ++i) {
            if (!read(&scene.noteMap.map[static_cast<size_t>(i)], sizeof(int16_t)))
                return false;
        }
    } else {
        scene.noteMap.reset();
    }

    if (version >= 13) {
        uint8_t chainEnabled = 0;
        if (!read(&chainEnabled, sizeof(chainEnabled)))
            return false;
        scene.chain.enabled = (chainEnabled != 0);
        if (!read(&scene.chain.entryCount, sizeof(scene.chain.entryCount)))
            return false;
        uint8_t chainMode = 0;
        if (!read(&chainMode, sizeof(chainMode)))
            return false;
        scene.chain.mode = static_cast<ChainMode>(chainMode);
        for (int i = 0; i < kMaxChainEntries; ++i) {
            uint8_t entryScene = 0;
            if (!read(&entryScene, sizeof(entryScene)))
                return false;
            scene.chain.entries[static_cast<size_t>(i)].scene = static_cast<SceneSelect>(entryScene);
            if (!read(&scene.chain.entries[static_cast<size_t>(i)].bars, sizeof(int)))
                return false;
        }
    } else {
        scene.chain = SceneChainConfig{};
    }

    scene.piece = {};
    if (version >= kPieceStateVersion) {
        if (!readPieceSettings(read, scene.piece))
            return false;
        if (piece && !readPiece(read, *piece, version))
            piece->passageCount = piece->entryCount = 0;
    }

    sanitizeSceneState(scene);
    return true;
}

} // namespace poly
