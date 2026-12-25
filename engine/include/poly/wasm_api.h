// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2024-2026 Jim Kennedy
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifdef __EMSCRIPTEN__
#define POLY_EXPORT __attribute__((used))
#else
#define POLY_EXPORT
#endif

typedef void* PolyContext;

POLY_EXPORT PolyContext poly_create();
POLY_EXPORT void poly_destroy(PolyContext ctx);

POLY_EXPORT int poly_preset_count();
POLY_EXPORT const char* poly_preset_name(int index);
POLY_EXPORT const char* poly_preset_description(int index);
POLY_EXPORT void poly_load_preset(PolyContext ctx, int index);

POLY_EXPORT int poly_render(PolyContext ctx, double ppqStart, double ppqEnd, double tempo, double sampleRate,
                            int blockSize, int playing, int looping, double loopStartPpq, double loopEndPpq,
                            int jumped);

POLY_EXPORT int poly_event_count(PolyContext ctx);
POLY_EXPORT double* poly_event_buffer(PolyContext ctx);

// M045 S01 T01: emission classification stream. Populated by the most recent
// poly_render call. Each emission is 5 doubles: [ppqPosition (grid), laneIndex,
// cycleStep, kind, shiftedPpqPosition]. kind: 0=Base, 1=Ghost, 2=Add, 3=Drop.
// shiftedPpqPosition is the post-timing-shift audible onset (== ppqPosition for
// Drop). Field count is poly_emission_fields_per_event(); drain reads that, not
// a hardcoded stride. The JS host drains this per render pass and pushes into a
// per-lane ring for the desk overlay and "played" timeline.
POLY_EXPORT int poly_emission_count(PolyContext ctx);
POLY_EXPORT double* poly_emission_buffer(PolyContext ctx);
POLY_EXPORT int poly_emission_fields_per_event();

POLY_EXPORT int poly_active_lane_count(PolyContext ctx);
POLY_EXPORT double poly_macro_value(PolyContext ctx, int index);
POLY_EXPORT void poly_set_macro(PolyContext ctx, int index, double value);

POLY_EXPORT void poly_edit_lane_int(PolyContext ctx, int lane, int field, int value);
POLY_EXPORT void poly_edit_lane_float(PolyContext ctx, int lane, int field, double value);
POLY_EXPORT int poly_lane_int(PolyContext ctx, int lane, int field);
POLY_EXPORT double poly_lane_float(PolyContext ctx, int lane, int field);

POLY_EXPORT int poly_lane_pattern(PolyContext ctx, int lane, int* out, int maxLen);
POLY_EXPORT float* poly_lane_micro_timing_ptr(PolyContext ctx, int lane);
POLY_EXPORT float* poly_lane_accents_ptr(PolyContext ctx, int lane);
POLY_EXPORT int* poly_lane_cells_ptr(PolyContext ctx, int lane);
POLY_EXPORT int poly_lane_fixed_pattern(PolyContext ctx, int lane, int* out, int maxLen);
POLY_EXPORT int poly_lane_envelope_count(PolyContext ctx, int lane);
POLY_EXPORT int poly_lane_envelope_active(PolyContext ctx, int lane, int index);
POLY_EXPORT int poly_lane_envelope_target(PolyContext ctx, int lane, int index);
POLY_EXPORT float poly_lane_envelope_period(PolyContext ctx, int lane, int index);
POLY_EXPORT float poly_lane_envelope_depth(PolyContext ctx, int lane, int index);

// M035 S02 T02: atomic reverse-Euclid MIDI import. Parses the dropped .mid
// bytes (poly::parseSMF), fits Euclidean lane parameters (poly::fitEuclidean,
// S01) and applies them into the selected scene's lane — all in one call. `data`
// points at `size` raw file bytes the JS host copied into the wasm heap. Returns
// 1 on success, 0 when the bytes are not a usable metrical SMF, the fit is
// degenerate, or the lane index is out of range (lane left untouched). The
// single parse+fit+apply path the web preview's fitMidi action routes to.
// Which notes: the lane's own midiNote when the file carries any, otherwise
// every note-on merged (OS13, open-source-launch M002/S03).
POLY_EXPORT int poly_import_midi(PolyContext ctx, int lane, const uint8_t* data, int size);

// M035 S03 T01: revert the most recent successful poly_import_midi on `lane`,
// atomically restoring the pre-import LaneConfig snapshot the engine captured.
// Returns 1 when a snapshot was restored, 0 when `lane` is out of range or there
// is nothing to revert (no prior import, or already reverted) — a safe no-op.
// Symmetric with poly_import_midi; the web preview's revertImport action routes
// here. Payload is {lane} only — no LaneConfig crosses the bridge (Decision D039).
POLY_EXPORT int poly_revert_import(PolyContext ctx, int lane);

POLY_EXPORT void poly_action_set_euclid(PolyContext ctx, int lane, int steps, int hits, int rotation);
POLY_EXPORT void poly_action_toggle_step(PolyContext ctx, int lane, int step);
POLY_EXPORT void poly_action_apply_preset(PolyContext ctx, int index);
// M043 S14 T01: scene-aware preset apply. `targetScene` is 0 = A, 1 = B; any
// other value falls back to the current selection. Morph selection routes to
// A because Morph is a render-time blend, not a writable slot.
POLY_EXPORT void poly_action_apply_preset_to_scene(PolyContext ctx, int index, int targetScene);
POLY_EXPORT void poly_action_select_scene(PolyContext ctx, int sceneSelect);
POLY_EXPORT int poly_scene_select(PolyContext ctx);
// M043 S14 T02: morph amount push/pull and scene-state snapshot for
// audible Morph playback. See wasm_api.cpp for rationale.
POLY_EXPORT void poly_set_morph(PolyContext ctx, double amount);
POLY_EXPORT double poly_morph_amount(PolyContext ctx);
POLY_EXPORT void poly_copy_scenes(PolyContext dst, PolyContext src);
POLY_EXPORT void poly_action_set_fixed_step(PolyContext ctx, int lane, int step, int on);
POLY_EXPORT void poly_action_set_micro_timing(PolyContext ctx, int lane, int step, float ms);
POLY_EXPORT void poly_action_set_accent(PolyContext ctx, int lane, int step, float value);
POLY_EXPORT void poly_action_set_cells(PolyContext ctx, int lane, const int* cells, int count);
POLY_EXPORT void poly_action_clear_cells(PolyContext ctx, int lane);
POLY_EXPORT void poly_action_set_envelope(PolyContext ctx, int lane, int index, int target, float period, float depth,
                                          int active);
POLY_EXPORT void poly_action_remove_envelope(PolyContext ctx, int lane, int index);

POLY_EXPORT uint64_t poly_seed(PolyContext ctx);
POLY_EXPORT void poly_set_seed(PolyContext ctx, uint64_t seed);

// central-africa M006/S02: the active lane count (- Lane / + Lane), clamped
// to 1..kMaxLanes, and Fill Now, which makes the next render pass a fill.
POLY_EXPORT void poly_set_active_lane_count(PolyContext ctx, int count);
POLY_EXPORT void poly_trigger_manual_fill(PolyContext ctx);

// M044 S07: scene chain wiring. JS chain edits reach the render path so
// enabling a chain in Try It / modal actually drives scene selection during
// playback, matching the plugin.
POLY_EXPORT void poly_set_chain_enabled(PolyContext ctx, int enabled);
POLY_EXPORT int poly_chain_enabled(PolyContext ctx);
POLY_EXPORT void poly_set_chain_mode(PolyContext ctx, int mode);
POLY_EXPORT int poly_chain_mode(PolyContext ctx);
POLY_EXPORT int poly_chain_entry_count(PolyContext ctx);
POLY_EXPORT int poly_chain_add_entry(PolyContext ctx, int scene, int bars);
POLY_EXPORT int poly_chain_remove_entry(PolyContext ctx, int index);
POLY_EXPORT void poly_set_chain_entry_scene(PolyContext ctx, int index, int scene);
POLY_EXPORT void poly_set_chain_entry_bars(PolyContext ctx, int index, int bars);
POLY_EXPORT int poly_chain_entry_scene(PolyContext ctx, int index);
POLY_EXPORT int poly_chain_entry_bars(PolyContext ctx, int index);

// groove-spec M002/S01: load a groove-spec document into the selected scene, or as the
// piece if it has an arrangement, and go back. A load returns 1, or 0 when the document
// was refused and nothing changed. The names, notices and refusals are those of the last
// load, and their text is valid until the next one. An index out of range gives "" or 0.
POLY_EXPORT int poly_load_spec(PolyContext ctx, const uint8_t* data, int size);
POLY_EXPORT int poly_spec_max_bytes();
POLY_EXPORT const char* poly_spec_lane_name(PolyContext ctx, int lane);
POLY_EXPORT int poly_spec_notice_count(PolyContext ctx);
POLY_EXPORT const char* poly_spec_notice(PolyContext ctx, int index);
POLY_EXPORT int poly_spec_refusal_count(PolyContext ctx);
POLY_EXPORT const char* poly_spec_refusal_kind(PolyContext ctx, int index);
POLY_EXPORT const char* poly_spec_refusal_reason(PolyContext ctx, int index);
POLY_EXPORT const char* poly_spec_refusal_lane(PolyContext ctx, int index);
POLY_EXPORT int poly_spec_refusal_line(PolyContext ctx, int index);
POLY_EXPORT int poly_spec_refusal_column(PolyContext ctx, int index);
// The scene poly_undo_spec would put back: 0 is A, 1 is B, -1 is none, or a piece. A
// preset applied to that scene ends the way back.
POLY_EXPORT int poly_spec_undo_scene(PolyContext ctx);
POLY_EXPORT int poly_undo_spec(PolyContext ctx);
// Copies one scene (0 is A, 1 is B) and nothing else, so that a load or an undo reaches
// a context that is playing without disturbing its chain.
POLY_EXPORT void poly_copy_scene(PolyContext dst, PolyContext src, int scene);

// groove-spec-v2 M003/S01: the piece. poly_render() plays it when one is loaded and it is
// chosen, and the scenes otherwise. A bar's length is in quarter notes. poly_copy_piece()
// gives another context the piece, its settings and the choice; the piece is shared, so
// neither context has to outlive the other.
POLY_EXPORT int poly_piece_loaded(PolyContext ctx);
POLY_EXPORT int poly_piece_chosen(PolyContext ctx);
POLY_EXPORT void poly_choose_piece(PolyContext ctx, int chosen);
POLY_EXPORT void poly_set_piece_playback(PolyContext ctx, int startBar, double barPpq, int repeat);
POLY_EXPORT void poly_copy_piece(PolyContext dst, PolyContext src);
// Copies a passage of the piece to a scene, 0 for A and 1 for B, and selects it. Returns 0,
// and changes nothing, if there is no such passage. poly_undo_spec() goes back.
POLY_EXPORT int poly_copy_passage(PolyContext ctx, int passage, int scene);
// What the page shows of it, as the plugin's page is told: pieceToJson() without a label,
// and piecePositionToJson() at a song position in quarter notes. The text is valid until the
// next call of either.
POLY_EXPORT const char* poly_piece_json(PolyContext ctx);
POLY_EXPORT const char* poly_piece_position_json(PolyContext ctx, double songPpq);

#ifdef __cplusplus
}
#endif
