// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2024-2026 Jim Kennedy
#pragma once

#include <array>
#include <string>
#include <string_view>

#include "poly/groove_spec.h"
#include "poly/piece_json.h"
#include "poly/scene.h"

namespace poly {

const char* roleToString(Role r);
const char* envTargetToString(EnvTarget t);
const char* sceneSelectToString(SceneSelect s);
std::string laneToJson(const LaneConfig& cfg, const std::string& name, int laneIndex);

// region:groove-state-to-json
using LaneNameFn = const std::string& (*)(int lane, void* ctx);

// The piece a project holds: pieceToJson() of it, and whether it plays and not the scenes.
struct PieceView {
    std::string_view json = "null";
    bool plays = false;
};

std::string grooveStateToJson(const GrooveState& gs, const SceneState& ss, LaneNameFn nameFunc, void* nameCtx,
                              const std::string& presetName, const PieceView& piece = {});
// endregion:groove-state-to-json

// The `specResult` message: what loading a groove spec (`action` "load") or going back
// ("undo") came to. `scene` is 0 for A and 1 for B, and -1 when `isPiece`, or when nothing
// changed. `fileName` is the file's name.
std::string specResultToJson(const std::string& action, bool ok, int scene, bool isPiece, const SpecOutcome& outcome,
                             const std::string& fileName);

} // namespace poly
