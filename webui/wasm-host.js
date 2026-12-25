'use strict';
/**
 * WASM host: PolyHost implementation backed by the real C++ engine compiled
 * to WebAssembly. Uses poly_render() for audio event generation and reads
 * back lane state via poly_lane_int/float() after mutations so the UI stays
 * in sync with the sanitized engine state.
 *
 * WebAudio voices are synthesized (same as mock-host). The bridge protocol
 * is identical — ui.js doesn't know or care which host is active.
 */
(function () {
  const { stepEighths, euclid, rotArr, cyc8, onsets, driftOffset, laneHitAt, hitVelocity } = window.PolyGrooveMath;

  const HUES = ['#F5B54A', '#E4604E', '#5AC8DA', '#9BC46B', '#B48AE0', '#E8A33D', '#4EBBE0', '#D47AB8'];
  const ROLES = ['Anchor pulse', 'Backbeat', 'Shimmer', 'Accent', 'Ghost', 'Ornament', 'Fill', 'Custom'];
  const ENV_TARGETS = ['Velocity', 'Density', 'Probability', 'AccentBias', 'NoteLength', 'TimingLooseness', 'ActivationWeight', 'FillLikelihood'];

  const LaneFieldInt = {
    MidiNote: 0, MidiChannel: 1, HitCount: 2, Rotation: 3, BaseVelocity: 4,
    GhostFloor: 5, Active: 6, Subdivision: 7, CycleSteps: 8, KotekanSource: 9,
    Timeline: 10, EnvelopeCount: 11, CellCount: 12,
    // M002 S01: appended in engine/src/wasm_api.cpp; indices must match.
    KotekanMode: 13, KotekanOverlap: 14,
    // central-africa M006/S02: appended in wasm_api.cpp.
    FillEveryNBars: 15, SeedLocked: 16,
  };

  const LaneFieldFloat = {
    Probability: 0, VelocitySpread: 1, HumanizeMs: 2, SwingAmount: 3,
    NoteDuration: 4, PhraseLength: 5, PhraseGap: 6, PhraseOffset: 7,
    MutationRate: 8, DriftRate: 9, TimingOffsetMs: 10, SyncopationOffset: 11,
    TempoMultiplier: 12, EmphasisProb: 13,
  };

  let Module = null;
  let engineCtx = null;

  let TEMPO = 126;
  const eighthSec = () => 60 / TEMPO / 2;
  const CONV = 120;

  const stateSubs = [];
  const frameSubs = [];
  let asyncMode = false;
  let pendingPush = false;

  function identityNoteMap() {
    const m = new Array(128);
    for (let i = 0; i < 128; i++) m[i] = i;
    return m;
  }

  // Engine-emitted preset lane metadata (M043 S11). Populated at boot from
  // Ordered category enum from presets.json — mirrors kFactoryPresetCategories
  // in engine/src/presets.cpp. Populated by loadPresetsJson() so the UI can
  // build a chip-row filter above the preset dropdown without needing another
  // engine accessor. See docs/preset-taxonomy.md.
  let presetCategories = [];
  // /poly/webui/presets.json — same file the site card consumes — so lane
  // labels, MIDI notes, and role hints never drift from the C++ engine.
  // presetsById[index] = { name, lanes: [{ noteNumber, roleLabel, ... }] }.
  let presetsById = null;

  // Human-readable per-lane labels derived from GM role: what the modal
  // shows above each strip. Falls back to "Lane N" until presets.json loads.
  const ROLE_LABEL_TO_NAME = {
    kick: 'Kick', snare: 'Snare', hat: 'Hi-hat', openhat: 'Open Hat',
    clap: 'Clap', ghost: 'Ghost', clave: 'Clave', woodblock: 'Woodblock',
    cowbell: 'Cowbell', tom: 'Tom', shaker: 'Shaker', tambourine: 'Tambourine',
    conga: 'Conga', bongo: 'Bongo', cajon: 'Cajon', darbuka: 'Darbuka',
    handclap: 'Handclap', castanets: 'Castanets', agogo: 'Agogo',
  };
  const ENGINE_ROLE_TO_UI = {
    AnchorPulse: 'Anchor pulse', Backbeat: 'Backbeat',
    Shimmer: 'Shimmer', Accent: 'Accent', Ghost: 'Ghost',
    Ornament: 'Ornament', Fill: 'Fill', Custom: 'Custom',
  };

  let currentPresetIndex = 9;
  let laneNames = ['Lane 1', 'Lane 2', 'Lane 3', 'Lane 4'];
  let laneRoles = ['Anchor pulse', 'Backbeat', 'Shimmer', 'Ghost'];
  // Role hint per lane, sourced from presets.json for sample resolution.
  // Cleared on init/apply of -1 so unknown lanes fall through to NAME_TO_ROLE.
  let laneRoleLabels = [];
  // M044 S06: per-scene label caches so Morph mode can snap lane names/roles
  // between A's and B's presets at the morph = 0.5 boundary, matching the
  // engine's snap-based interpolateLane behavior. Populated in applyPreset()
  // and consumed by activeLaneLabels() below. sceneA is seeded to the same
  // defaults as laneNames/laneRoles so a modal opened at Morph before any
  // preset is loaded still gets sensible strings.
  let laneNamesA = laneNames.slice();
  let laneRolesA = laneRoles.slice();
  let laneRoleLabelsA = [];
  let laneNamesB = laneNames.slice();
  let laneRolesB = laneRoles.slice();
  let laneRoleLabelsB = [];

  const state = {
    preset: '', seed: 0, tempo: TEMPO,
    scene: 'A', morph: 0,
    chain: { enabled: false, mode: 0, entryCount: 0, entries: [] },
    macros: { complexity: 0, density: 0, syncopation: 0, swing: 0, tension: 0, humanize: 0 },
    lanes: [],
    presets: [],
    noteMap: identityNoteMap(),
    // groove-spec-v2 M003/S02: the piece, whether it plays, and where it starts.
    piece: null,
    plays: 'scenes',
    pieceStart: { bar: 1, ppq: 0, repeat: false },
    // Flips to true once the sample manifest has been fetched and decoded (or
    // has permanently fallen back to synth on manifest failure). UI gates the
    // Play button on this so a user gesture can't outrun decodeAudioData —
    // previously the transport flag flipped immediately and the desk animated
    // as if playing while nothing was audible until buffers landed.
    samplesReady: false,
  };

  function readLaneFromWasm(laneIdx) {
    const li = Module._poly_lane_int;
    const lf = Module._poly_lane_float;

    const steps = li(engineCtx, laneIdx, LaneFieldInt.CycleSteps);
    const hits = li(engineCtx, laneIdx, LaneFieldInt.HitCount);
    const rot = li(engineCtx, laneIdx, LaneFieldInt.Rotation);
    const subdivision = li(engineCtx, laneIdx, LaneFieldInt.Subdivision);
    const stepLen = stepEighths(subdivision, lf(engineCtx, laneIdx, LaneFieldFloat.TempoMultiplier));
    const cellCount = li(engineCtx, laneIdx, LaneFieldInt.CellCount);
    const timeline = li(engineCtx, laneIdx, LaneFieldInt.Timeline) !== 0;

    let pattern;
    if (timeline) {
      const bufPtr = Module._malloc(steps * 4);
      const len = Module._poly_lane_fixed_pattern(engineCtx, laneIdx, bufPtr, steps);
      pattern = [];
      for (let i = 0; i < len; i++) pattern.push(Module.HEAP32[(bufPtr >> 2) + i]);
      Module._free(bufPtr);
    } else {
      pattern = rotArr(euclid(hits, steps), rot);
    }

    let cells = null;
    if (cellCount > 0) {
      const cellsPtr = Module._poly_lane_cells_ptr(engineCtx, laneIdx);
      if (cellsPtr) {
        cells = [];
        for (let i = 0; i < cellCount; i++) cells.push(Module.HEAP32[(cellsPtr >> 2) + i]);
      }
    }

    const mtPtr = Module._poly_lane_micro_timing_ptr(engineCtx, laneIdx);
    const mt = new Array(steps).fill(0);
    if (mtPtr) {
      for (let i = 0; i < steps; i++) mt[i] = Module.HEAPF32[(mtPtr >> 2) + i];
    }

    const accentsPtr = Module._poly_lane_accents_ptr(engineCtx, laneIdx);
    const accents = new Array(steps).fill(0);
    if (accentsPtr) {
      for (let i = 0; i < steps; i++) accents[i] = Module.HEAPF32[(accentsPtr >> 2) + i];
    }

    const envCount = Module._poly_lane_envelope_count(engineCtx, laneIdx);
    const envs = [];
    for (let i = 0; i < envCount; i++) {
      envs.push({
        target: ENV_TARGETS[Module._poly_lane_envelope_target(engineCtx, laneIdx, i)] || 'Velocity',
        period: Module._poly_lane_envelope_period(engineCtx, laneIdx, i),
        depth: Module._poly_lane_envelope_depth(engineCtx, laneIdx, i),
        on: Module._poly_lane_envelope_active(engineCtx, laneIdx, i) !== 0,
      });
    }

    return {
      name: laneNames[laneIdx] || `Lane ${laneIdx + 1}`,
      role: laneRoles[laneIdx] || 'Custom',
      note: li(engineCtx, laneIdx, LaneFieldInt.MidiNote),
      ch: li(engineCtx, laneIdx, LaneFieldInt.MidiChannel),
      steps,
      subdivision,
      stepLen,
      vel: li(engineCtx, laneIdx, LaneFieldInt.BaseVelocity),
      prob: lf(engineCtx, laneIdx, LaneFieldFloat.Probability),
      spread: lf(engineCtx, laneIdx, LaneFieldFloat.VelocitySpread),
      ghost: li(engineCtx, laneIdx, LaneFieldInt.GhostFloor),
      push: lf(engineCtx, laneIdx, LaneFieldFloat.TimingOffsetMs),
      hits,
      rot,
      timeline,
      fixed: timeline ? pattern.slice() : null,
      pattern,
      cells,
      cellCount,
      mt,
      envs,
      hue: HUES[laneIdx % 8],
      active: li(engineCtx, laneIdx, LaneFieldInt.Active) !== 0,
      humanize: lf(engineCtx, laneIdx, LaneFieldFloat.HumanizeMs),
      swing: lf(engineCtx, laneIdx, LaneFieldFloat.SwingAmount),
      duration: lf(engineCtx, laneIdx, LaneFieldFloat.NoteDuration),
      emphasisProb: lf(engineCtx, laneIdx, LaneFieldFloat.EmphasisProb),
      timingOffset: lf(engineCtx, laneIdx, LaneFieldFloat.TimingOffsetMs),
      mutationRate: lf(engineCtx, laneIdx, LaneFieldFloat.MutationRate),
      driftRate: lf(engineCtx, laneIdx, LaneFieldFloat.DriftRate),
      phraseLength: lf(engineCtx, laneIdx, LaneFieldFloat.PhraseLength),
      phraseGap: lf(engineCtx, laneIdx, LaneFieldFloat.PhraseGap),
      phraseOffset: lf(engineCtx, laneIdx, LaneFieldFloat.PhraseOffset),
      tempoMultiplier: lf(engineCtx, laneIdx, LaneFieldFloat.TempoMultiplier),
      kotekanSource: li(engineCtx, laneIdx, LaneFieldInt.KotekanSource),
      kotekanMode: li(engineCtx, laneIdx, LaneFieldInt.KotekanMode),
      kotekanOverlap: li(engineCtx, laneIdx, LaneFieldInt.KotekanOverlap),
      fillEveryN: li(engineCtx, laneIdx, LaneFieldInt.FillEveryNBars),
      seedLocked: li(engineCtx, laneIdx, LaneFieldInt.SeedLocked) !== 0,
      accents,
    };
  }

  // M045 S01 T02: per-lane emission ring buffer. Populated by drainEmissions()
  // in the schedule() loop from the engine's poly_emission_buffer, then read by
  // the desk overlay to render mutation adds/drops/ghost hits truthfully.
  // Fixed-cap circular buffer with pre-allocated slot objects so the drain
  // loop never allocates.
  const EMISSION_CAP = 32;
  const EMISSION_KIND_LABELS = ['base', 'ghost', 'add', 'drop'];

  function initLaneEmissions(lane) {
    const ring = new Array(EMISSION_CAP);
    for (let i = 0; i < EMISSION_CAP; i++) {
      ring[i] = { ppq: 0, shiftedPpq: 0, step: 0, kind: 'base' };
    }
    lane.emissions = ring;
    lane._emHead = 0;
    lane._emCount = 0;
  }

  function resetLaneEmissions(lane) {
    if (!lane) return;
    lane._emHead = 0;
    lane._emCount = 0;
  }

  function readEmissionsOrdered(lane) {
    if (!lane || !lane.emissions || !lane._emCount) return [];
    const cap = EMISSION_CAP;
    const start = (lane._emHead - lane._emCount + cap) % cap;
    const out = new Array(lane._emCount);
    for (let i = 0; i < lane._emCount; i++) {
      const src = lane.emissions[(start + i) % cap];
      out[i] = { ppq: src.ppq, shiftedPpq: src.shiftedPpq, step: src.step, kind: src.kind };
    }
    return out;
  }

  function drainEmissions(sourceCtx) {
    if (!sourceCtx || !Module || !Module._poly_emission_count) return;
    const count = Module._poly_emission_count(sourceCtx);
    if (count <= 0) return;
    const ptr = Module._poly_emission_buffer(sourceCtx);
    if (!ptr) return;
    const fpe = Module._poly_emission_fields_per_event();
    const base = ptr >> 3;
    for (let i = 0; i < count; i++) {
      const off = base + i * fpe;
      const laneIdx = Module.HEAPF64[off + 1] | 0;
      const lane = state.lanes[laneIdx];
      if (!lane || !lane.emissions) continue;
      const slot = lane.emissions[lane._emHead];
      slot.ppq = Module.HEAPF64[off + 0];
      slot.step = Module.HEAPF64[off + 2] | 0;
      const kindIdx = Module.HEAPF64[off + 3] | 0;
      slot.kind = EMISSION_KIND_LABELS[kindIdx] || 'base';
      // [4]=post-timing-shift onset (swing/syncopation/micro-timing/humanize/
      // offset applied). Falls back to grid ppq if a legacy 4-field build is
      // loaded (fpe===4 → HEAPF64[off+4] would read the next event's ppq, so
      // guard on stride).
      slot.shiftedPpq = fpe > 4 ? Module.HEAPF64[off + 4] : slot.ppq;
      lane._emHead = (lane._emHead + 1) % EMISSION_CAP;
      if (lane._emCount < EMISSION_CAP) lane._emCount++;
    }
  }

  function syncStateFromWasm() {
    const laneCount = Module._poly_active_lane_count(engineCtx);
    state.lanes = [];
    for (let i = 0; i < laneCount; i++) {
      const lane = readLaneFromWasm(i);
      initLaneEmissions(lane);
      state.lanes.push(lane);
    }
    state.macros = {
      complexity: Module._poly_macro_value(engineCtx, 0),
      density: Module._poly_macro_value(engineCtx, 1),
      syncopation: Module._poly_macro_value(engineCtx, 2),
      swing: Module._poly_macro_value(engineCtx, 3),
      tension: Module._poly_macro_value(engineCtx, 4),
      humanize: Module._poly_macro_value(engineCtx, 5),
    };
    state.seed = Number(Module._poly_seed(engineCtx));
    state.plays = playsPiece() ? 'piece' : 'scenes';
  }

  const emitState = () => {
    if (asyncMode) { pendingPush = true; return; }
    stateSubs.forEach((cb) => cb(state));
  };

  function flushState() {
    if (pendingPush) {
      pendingPush = false;
      stateSubs.forEach((cb) => cb(state));
    }
  }

  function labelsFromPresetEntry(entry) {
    const names = [];
    const roles = [];
    const labels = [];
    for (const lane of entry.lanes || []) {
      const roleLabel = (lane.roleLabel || '').toLowerCase();
      names.push(ROLE_LABEL_TO_NAME[roleLabel] || roleLabel.replace(/^./, (c) => c.toUpperCase()) || 'Lane');
      roles.push(ENGINE_ROLE_TO_UI[lane.role] || 'Custom');
      labels.push(roleLabel);
    }
    return { names, roles, labels };
  }

  // M043 S14 T01: A/B scene isolation regression fix. Before this change,
  // applyPreset called _poly_action_apply_preset which overwrote the engine's
  // single GrooveState regardless of state.scene, so loading a preset into B
  // clobbered A. The engine now holds a full SceneState (SceneSelect::A|B|Morph
  // + sceneA + sceneB, mirroring plugin/source/processor.cpp), and this
  // routes through _poly_action_apply_preset_to_scene which writes only into
  // the target scene. Morph selection routes to A because Morph is a
  // render-time blend, not a writable slot.
  function sceneTargetFromState() {
    return state.scene === 'B' ? 1 : 0;
  }

  // M044 S06: mirror the per-scene laneNames/laneRoles/laneRoleLabels caches
  // into the module-scope active variables that readLaneFromWasm consumes.
  // Under SceneSelect::Morph the engine's readState() interpolates lane fields
  // by snapping at t=0.5; do the same for labels so the desk shows B's names
  // once the audible sample flips to B.
  function activateLabelsForScene(scene, morph) {
    if (scene === 'Morph') {
      const useB = (morph ?? 0) >= 0.5;
      laneNames = useB ? laneNamesB.slice() : laneNamesA.slice();
      laneRoles = useB ? laneRolesB.slice() : laneRolesA.slice();
      laneRoleLabels = useB ? laneRoleLabelsB.slice() : laneRoleLabelsA.slice();
    } else if (scene === 'B') {
      laneNames = laneNamesB.slice();
      laneRoles = laneRolesB.slice();
      laneRoleLabels = laneRoleLabelsB.slice();
    } else {
      laneNames = laneNamesA.slice();
      laneRoles = laneRolesA.slice();
      laneRoleLabels = laneRoleLabelsA.slice();
    }
  }

  function applyPreset(index) {
    const targetScene = sceneTargetFromState();
    let nextNames, nextRoles, nextLabels;
    if (index === -1) {
      forBoth((c) => Module._poly_action_apply_preset_to_scene(c, 0, targetScene));
      currentPresetIndex = -1;
      nextNames = ['Lane 1', 'Lane 2', 'Lane 3', 'Lane 4'];
      nextRoles = ['Anchor pulse', 'Backbeat', 'Shimmer', 'Ghost'];
      nextLabels = [];
      state.preset = 'Init';
      state.morph = 0;
      state.chain = { enabled: false, mode: 0, entryCount: 0, entries: [] };
      // M044 S07: keep engine chain state aligned with the JS shadow reset so
      // Init doesn't leave stale entries driving playback.
      Module._poly_set_chain_enabled(engineCtx, 0);
      Module._poly_set_chain_mode(engineCtx, 0);
      while (Module._poly_chain_entry_count(engineCtx) > 0)
        Module._poly_chain_remove_entry(engineCtx, 0);
      if (playbackCtx) {
        Module._poly_set_chain_enabled(playbackCtx, 0);
        Module._poly_set_chain_mode(playbackCtx, 0);
        while (Module._poly_chain_entry_count(playbackCtx) > 0)
          Module._poly_chain_remove_entry(playbackCtx, 0);
      }
      probe.engineChainEnabled = 0;
      probe.engineChainEntryCount = 0;
      state.noteMap = identityNoteMap();
    } else if (index >= 0 && index < Module._poly_preset_count()) {
      // M006/S01: into the playing context too, so a preset chosen while
      // playing is the one heard.
      forBoth((c) => Module._poly_action_apply_preset_to_scene(c, index, targetScene));
      currentPresetIndex = index;
      const engineName = Module.UTF8ToString(Module._poly_preset_name(index));
      const entry = presetsById && presetsById[index];
      if (entry) {
        const meta = labelsFromPresetEntry(entry);
        nextNames = meta.names;
        nextRoles = meta.roles;
        nextLabels = meta.labels;
      } else {
        // presets.json missing or index out of range: keep engine-driven state,
        // fall back to generic labels so the modal still renders.
        const laneCount = Module._poly_active_lane_count(engineCtx);
        nextNames = Array.from({ length: laneCount }, (_, i) => `Lane ${i + 1}`);
        nextRoles = nextNames.map(() => 'Custom');
        nextLabels = [];
      }
      state.preset = engineName;
      console.info(
        `[wasm-host] applied ${engineName} to scene ${targetScene === 1 ? 'B' : 'A'} (${nextNames.length} lanes)`
      );
    } else {
      return;
    }
    if (targetScene === 1) {
      probe.sceneBPreset = state.preset;
      laneNamesB = nextNames.slice();
      laneRolesB = nextRoles.slice();
      laneRoleLabelsB = nextLabels.slice();
    } else {
      probe.sceneAPreset = state.preset;
      laneNamesA = nextNames.slice();
      laneRolesA = nextRoles.slice();
      laneRoleLabelsA = nextLabels.slice();
    }
    activateLabelsForScene(state.scene, state.morph);
    probe.currentPreset = state.preset;
    probe.laneRoleLabels = laneRoleLabels.slice();
    syncStateFromWasm();
    // Rebuild sample-selection tables from the new lane set. Safe when
    // sampleManifest is still null (rebuildSampleSelection guards on it) —
    // ensureSamplesLoaded calls this again once the manifest is decoded.
    rebuildSampleSelection();
    // Proactive decode: kick off the manifest fetch + decodeAudioData as soon
    // as a preset is selected so the buffers are warm before the user clicks
    // Play. Idempotent — samplesPromise is cached, so subsequent preset
    // switches are no-ops. The returned promise is intentionally not awaited
    // here: UI gates the Play button on state.samplesReady instead.
    ensureSamplesLoaded();
  }

  /* ---------- WebAudio preview voices ---------- */
  // playbackCtx is a dedicated scratch engine context used for real-time
  // audible playback. Kept separate from engineCtx (which owns UI/edit state)
  // so param edits and Play state stay independent — and so a fresh Play
  // click re-seeds phrase/drift/RNG deterministically from the current preset.
  let ctx = null, playing = false, startAt = 0, schedTimer = null, _nb = null;
  // Transport intent (`playing`) flips synchronously on Play click; audible
  // playback (`audible`) only flips true after the scheduler actually starts,
  // which is post-decode. Frame + probe expose `audible` so the desk can't
  // animate "as if playing" during the ~200-500ms decodeAudioData window.
  let audible = false;
  let playbackCtx = 0;
  let playbackNextPpq = 0.0;
  let playbackRenderIter = 0;
  const PLAYBACK_CHUNK_QUARTERS = 1;
  const PLAYBACK_SAMPLE_RATE = 44100;
  const PLAYBACK_BLOCK_SIZE = 512;
  const PLAYBACK_LOOKAHEAD_SEC = 0.14;
  // M006/S05 test hook: a spec may hold the clock at a given eighth so the
  // playhead can be checked at a known position. Unset in normal use.
  const now8 = () =>
    typeof window.__polyHoldClock8 === 'number'
      ? window.__polyHoldClock8
      : audible && ctx
        ? (ctx.currentTime - startAt) / eighthSec()
        : 0;

  // Sample-backed playback (M043 S09, sample-selection parity fix).
  // Both surfaces resolve samples by (MIDI note, preferred role) — mirrors
  // site/src/audio/sample-loader.ts::pickEntryForNote. Old first-hit-per-role
  // preload picked the wrong sample for any preset whose lane note didn't
  // match the first manifest entry's note (e.g. Elvin Jones note-51 cymbal
  // silently played china instead of ride).
  const NAME_TO_ROLE = {
    'kick': 'kick', 'bass': 'kick', 'davul': 'kick', 'surdo': 'kick',
    'mrid bass': 'kick', 'fixed': 'kick',
    'snare': 'snare', 'rim': 'snare', 'tamborim': 'snare', 'mrid treble': 'snare',
    'hi-hat': 'hat', 'open hat': 'hat', 'pandeiro': 'hat', 'shimmer': 'hat',
    'kanjira': 'hat', 'glitch': 'hat', 'pulse': 'hat',
    'tom': 'tom', 'ghost tom': 'tom', 'ghost': 'tom', 'gong': 'tom', 'drifting': 'tom',
    'shaker': 'shaker', 'perc': 'shaker',
    'clave': 'clave',
    'conga': 'conga', 'djembe': 'conga',
    'darbuka': 'darbuka',
    'cowbell': 'cowbell', 'bell': 'cowbell', 'ghatam': 'cowbell', 'sangsih': 'cowbell',
    'agogo': 'agogo', 'polos': 'agogo', 'zurna': 'agogo',
  };
  const DEFAULT_ROLE = 'hat';

  function roleForLaneName(name, laneIdx) {
    // Prefer the engine's per-lane roleLabel (from presets.json) when available.
    // Falls back to the name→role table for synthetic/init lanes that never
    // came from a preset entry.
    if (typeof laneIdx === 'number' && laneRoleLabels[laneIdx]) {
      return laneRoleLabels[laneIdx];
    }
    return NAME_TO_ROLE[(name || '').toLowerCase().trim()] || DEFAULT_ROLE;
  }

  // Every manifest entry decoded once, keyed by file. Selection at voice time
  // resolves file → buffer via buffersByFile.get(file). Card's sample-loader
  // caches per-file too (bufferCache in createSampleLoader).
  const buffersByFile = new Map();
  // Full manifest kept for pickEntryForNote(). Null until ensureSamplesLoaded
  // completes; guard callers accordingly.
  let sampleManifest = null;
  // Per-preset (rebuilt in applyPreset from state.lanes + laneRoleLabels):
  // preferredRolesByNote[note] = preferredRole. Same construction as the card
  // (first lane's role wins on collision). noteToFileCache memoises the file
  // pickEntryForNote resolves for each note.
  const preferredRolesByNote = new Map();
  const noteToFileCache = new Map();

  // Mirrors site/src/audio/sample-loader.ts::pickEntryForNote. Keep in sync.
  function pickEntryForNote(manifest, note, preferredRole) {
    if (!manifest || !Array.isArray(manifest.samples)) return null;
    if (preferredRole) {
      const roleMatch = manifest.samples.find(
        (entry) => entry.role === preferredRole
                && Array.isArray(entry.midiNotes)
                && entry.midiNotes.includes(note),
      );
      if (roleMatch) return roleMatch;
    }
    return manifest.samples.find(
      (entry) => Array.isArray(entry.midiNotes) && entry.midiNotes.includes(note),
    ) || null;
  }

  function pickFileForNote(note) {
    if (noteToFileCache.has(note)) return noteToFileCache.get(note);
    const preferredRole = preferredRolesByNote.get(note);
    const entry = pickEntryForNote(sampleManifest, note, preferredRole);
    const file = entry ? entry.file : null;
    noteToFileCache.set(note, file);
    return file;
  }

  // Rebuild preferredRolesByNote + noteToFileCache after applyPreset() so the
  // next Play resolves lanes against the newly-loaded preset's notes. Called
  // at the end of applyPreset, after syncStateFromWasm has populated
  // state.lanes with post-preset lane data.
  function rebuildSampleSelection() {
    preferredRolesByNote.clear();
    noteToFileCache.clear();
    probe.sampleFilesByNote = {};
    // A piece has lanes of its own. The scenes' labels, which go by place, say nothing of them.
    const inPiece = playsPiece();
    const lanes = inPiece ? state.piece.laneNames.map((name, i) => ({ name, note: state.piece.laneNotes[i] })) : state.lanes;
    for (let i = 0; i < lanes.length; i++) {
      const lane = lanes[i];
      if (!lane) continue;
      const note = lane.note | 0;
      const role = roleForLaneName(lane.name, inPiece ? undefined : i);
      if (!preferredRolesByNote.has(note)) preferredRolesByNote.set(note, role);
    }
    // Eagerly resolve file per note so the sample-equivalence gate can read
    // probe.sampleFilesByNote without waiting for playback. Cached values will
    // be reused by pickFileForNote at voice time.
    for (const [note] of preferredRolesByNote) {
      const file = pickFileForNote(note);
      if (file) probe.sampleFilesByNote[note] = file;
    }
  }
  // S11 T06 extends the probe with:
  //   - missingRoles / missingRolesFired / lastError: first CI-observable
  //     signal that sampleVoice() fell through to synthVoice(); only populated
  //     when !fallbackActive so single-role misses don't get double-attributed
  //     to the manifest-total-failure branch.
  //   - measuredRmsDb: rolling RMS (dBFS) of the shared voice bus for
  //     cross-surface loudness parity with the card scheduler.
  const probe = {
    nodesStarted: 0,
    samplesLoaded: 0,
    currentPreset: '',
    // M043 S14 T01: per-scene tracking so control-audit spec can assert that
    // loading a preset into B does not disturb the preset name held in A.
    sceneAPreset: 'Init',
    sceneBPreset: 'Init',
    // M043 S14 T02: mirror the morph amount pushed to the engine so tests can
    // observe the value the audible playback is interpolating against.
    morphAmount: 0,
    // M043 S14 T05: playing flag mirrored from the closed-over `playing` local
    // so control-audit can read a stable observable for Play/Stop without
    // guessing at internal state via nodesStarted deltas.
    playing: false,
    fallbackActive: false,
    laneRoleLabels: [],
    // A "missing role" here means: preferredRole did not match any manifest
    // entry AND there was no note-level fallback. Under the sample-selection
    // parity fix, single-role manifest gaps that DO have a note-level fallback
    // are silently resolved (matches the card's pickEntryForNote behavior);
    // only true hard misses populate this field.
    missingRoles: [],
    missingRolesFired: false,
    // Per-note hard misses — populated when pickFileForNote returns null (no
    // entry matches the requested note at all). Consumed by the S11 negative
    // test to prove note-stripped manifests surface an error.
    missingNotes: [],
    lastError: null,
    measuredRmsDb: -Infinity,
    // Sample-selection equivalence probe: { [midiNote]: file } populated by
    // rebuildSampleSelection() at applyPreset time. The sample-equivalence
    // gate asserts these match the card's PolyAudioProbe.sampleFilesByNote for
    // every lane in every preset — proves both surfaces pick the same file.
    sampleFilesByNote: {},
    // M044 S06 T03: bumped every time voice() falls through to synthVoice()
    // (either because pickFileForNote returned null OR because buffersByFile
    // didn't have the file yet — the startup race). The first-bar-parity gate
    // asserts this is 0 after ~1 bar of playback, proving no synth substitution
    // reached the user during the first bar. Complements missingNotes/Roles
    // which are gated by samplesReady and so miss cold-start races by design.
    synthVoiceCount: 0,
    // M044 S07: mirrored engine chain state, refreshed on each chain edit and
    // on selectScene. Lets the modal-chain-flow spec prove JS chain edits
    // actually reached the WASM engine (the S07 fix) rather than sitting in
    // the JS shadow only.
    engineChainEnabled: 0,
    engineChainEntryCount: 0,
  };
  window.__polyAudioProbe = probe;
  let samplesPromise = null;
  // True once samplesPromise has resolved (successfully or not). Gates
  // missingRoles population so cold-start voices — which fire before decode
  // completes — don't get double-attributed as manifest gaps.
  let samplesReady = false;
  // Shared voice bus + analyser tap (S11 T06). Created lazily inside
  // togglePlay() the first time ctx exists so tests always see them by the
  // time nodesStarted > 0.
  let voiceBus = null;
  let analyser = null;
  let rmsFrame = null;

  function ensureAnalyserTap() {
    if (!ctx || voiceBus) return;
    voiceBus = ctx.createGain();
    voiceBus.gain.value = 1;
    analyser = ctx.createAnalyser();
    analyser.fftSize = 2048;
    analyser.smoothingTimeConstant = 0;
    voiceBus.connect(analyser);
    analyser.connect(ctx.destination);
  }

  function voiceOut() {
    // Preserves the pre-S11-T06 topology (direct ctx.destination) when the
    // analyser tap hasn't been created yet (e.g. cold ctx). Once ensureAnalyserTap
    // runs, all voices flow through the shared bus and the analyser sees the
    // real mix.
    return voiceBus || ctx.destination;
  }

  function startRmsSampler() {
    if (rmsFrame !== null || !analyser) return;
    const buf = new Float32Array(analyser.fftSize);
    // Peak-hold: RAF sampling at 60 Hz can miss short hits between silent gaps
    // in sparse presets (Reich, Nancarrow). The audible-floor check wants
    // "was signal ever seen since Play started" — expose the peak, reset on
    // stopRmsSampler().
    let peakDb = -Infinity;
    const tick = () => {
      if (!analyser) return;
      analyser.getFloatTimeDomainData(buf);
      let sum = 0;
      for (let i = 0; i < buf.length; i++) sum += buf[i] * buf[i];
      const rms = Math.sqrt(sum / buf.length);
      if (rms > 0) {
        const db = 20 * Math.log10(rms);
        if (db > peakDb) peakDb = db;
      }
      probe.measuredRmsDb = peakDb;
      rmsFrame = requestAnimationFrame(tick);
    };
    rmsFrame = requestAnimationFrame(tick);
  }

  function stopRmsSampler() {
    if (rmsFrame !== null) {
      cancelAnimationFrame(rmsFrame);
      rmsFrame = null;
    }
    probe.measuredRmsDb = -Infinity;
  }

  function samplesBasePath() {
    return new URL('../samples/', location.href).href;
  }

  // Attempt to create a suspended AudioContext without a user gesture so
  // decodeAudioData can run before Play. decodeAudioData is legal on a
  // suspended context; only resume()/start() need a gesture. Some browsers
  // (older Safari) may throw here — falls through to lazy creation in
  // togglePlay.
  function ensureCtx() {
    if (ctx) return ctx;
    try {
      ctx = new (window.AudioContext || window.webkitAudioContext)();
    } catch (e) {
      ctx = null;
    }
    return ctx;
  }

  async function ensureSamplesLoaded() {
    if (samplesPromise) return samplesPromise;
    // Try to create a suspended ctx up front so preset-select can drive the
    // decode without waiting for the first Play click. If ctx creation is
    // blocked (rare), fall back to the historical "deferred until togglePlay"
    // path — samplesReady stays false so the UI keeps the Play button
    // enabled-but-not-loading and togglePlay will handle it there.
    if (!ctx) ensureCtx();
    if (!ctx) return;
    samplesPromise = (async () => {
      const base = samplesBasePath();
      try {
        const res = await fetch(base + 'manifest.json');
        if (!res.ok) throw new Error(`manifest ${res.status}`);
        const manifest = await res.json();
        sampleManifest = manifest;

        // Decode every unique file in the manifest so pickEntryForNote can
        // pick any (note, role) match at voice time — same reachability the
        // card's per-note bufferCache offers but eagerly warmed.
        const files = new Set();
        for (const s of manifest.samples || []) {
          if (s && typeof s.file === 'string') files.add(s.file);
        }
        await Promise.all(Array.from(files).map(async (file) => {
          try {
            const r = await fetch(base + file);
            if (!r.ok) throw new Error(`fetch ${file} -> ${r.status}`);
            const buf = await r.arrayBuffer();
            const audio = await ctx.decodeAudioData(buf);
            buffersByFile.set(file, audio);
            probe.samplesLoaded++;
          } catch (e) {
            console.warn('[wasm-host] sample skipped:', file, e.message);
          }
        }));
        if (buffersByFile.size === 0) throw new Error('no samples decoded');
        // Now that samples exist, resolve sampleFilesByNote for the currently
        // loaded preset — rebuildSampleSelection may have run before samples
        // decoded, so the eager map may be stale on cold start.
        rebuildSampleSelection();
      } catch (e) {
        console.warn('[wasm-host] manifest load failed, synth fallback active:', e.message);
        probe.fallbackActive = true;
      } finally {
        samplesReady = true;
        state.samplesReady = true;
        emitState();
      }
    })();
    return samplesPromise;
  }

  function noiseBuf() {
    if (_nb) return _nb;
    _nb = ctx.createBuffer(1, ctx.sampleRate * 0.2, ctx.sampleRate);
    const d = _nb.getChannelData(0);
    for (let i = 0; i < d.length; i++) d[i] = Math.random() * 2 - 1;
    return _nb;
  }

  function sampleVoice(note, role, when, v) {
    const file = pickFileForNote(note);
    const buf = file ? buffersByFile.get(file) : null;
    if (!buf) {
      // Two guards mirror the pre-fix logic:
      //   samplesReady — cold-start voices fire before manifest decode
      //   completes; ignore those so the miss isn't double-attributed.
      //   !fallbackActive — the manifest-total-failure branch is already
      //   surfaced by the S10 gate; don't double-count.
      if (samplesReady && !probe.fallbackActive) {
        if (!probe.missingNotes.includes(note)) probe.missingNotes.push(note);
        if (role && !probe.missingRoles.includes(role)) probe.missingRoles.push(role);
        probe.missingRolesFired = true;
        // Same error format as site/src/audio/sample-loader.ts:91 — lets the
        // negative test assert one pattern against both surfaces.
        probe.lastError = `no sample for MIDI note ${note}`;
      }
      return false;
    }
    // Remember what actually fired so the sample-equivalence gate can compare
    // against the card without needing a probe on every note-on.
    if (!(note in probe.sampleFilesByNote) && file) {
      probe.sampleFilesByNote[note] = file;
    }
    const src = ctx.createBufferSource();
    const g = ctx.createGain();
    src.buffer = buf;
    // Unified gain staging with the site card scheduler (M043 S11 T03):
    // both surfaces play sample buffers at raw velocity/127 with no per-role
    // trim. Keeps RMS delta between card and Try It within ±3 dB.
    g.gain.setValueAtTime(Math.max(0, Math.min(1, v)), when);
    src.connect(g); g.connect(voiceOut());
    src.start(when);
    probe.nodesStarted++;
    return true;
  }

  function synthVoice(l, when, v) {
    if (l.name === 'Kick') {
      const o = ctx.createOscillator(), g = ctx.createGain();
      o.type = 'sine';
      o.frequency.setValueAtTime(120, when);
      o.frequency.exponentialRampToValueAtTime(44, when + 0.11);
      g.gain.setValueAtTime(v, when);
      g.gain.exponentialRampToValueAtTime(0.001, when + 0.24);
      o.connect(g); g.connect(voiceOut()); o.start(when); o.stop(when + 0.26);
    } else if (l.name === 'Bell') {
      [562, 845].forEach((f, i) => {
        const o = ctx.createOscillator(), g = ctx.createGain(), bp = ctx.createBiquadFilter();
        o.type = 'square'; o.frequency.value = f;
        bp.type = 'bandpass'; bp.frequency.value = f; bp.Q.value = 4;
        g.gain.setValueAtTime(v * (i ? 0.4 : 0.62), when);
        g.gain.exponentialRampToValueAtTime(0.001, when + 0.12);
        o.connect(bp); bp.connect(g); g.connect(voiceOut()); o.start(when); o.stop(when + 0.14);
      });
    } else if (l.name === 'Snare') {
      const s = ctx.createBufferSource(), g = ctx.createGain(), hp = ctx.createBiquadFilter();
      s.buffer = noiseBuf(); hp.type = 'highpass'; hp.frequency.value = 1400;
      g.gain.setValueAtTime(v * 0.8, when);
      g.gain.exponentialRampToValueAtTime(0.001, when + 0.14);
      s.connect(hp); hp.connect(g); g.connect(voiceOut()); s.start(when); s.stop(when + 0.15);
    } else if (l.name === 'Shaker') {
      const s = ctx.createBufferSource(), g = ctx.createGain(), hp = ctx.createBiquadFilter();
      s.buffer = noiseBuf(); hp.type = 'highpass'; hp.frequency.value = 6200;
      g.gain.setValueAtTime(v * 0.55, when);
      g.gain.exponentialRampToValueAtTime(0.001, when + 0.055);
      s.connect(hp); hp.connect(g); g.connect(voiceOut()); s.start(when); s.stop(when + 0.06);
    } else {
      const o = ctx.createOscillator(), g = ctx.createGain();
      o.type = 'sine';
      o.frequency.setValueAtTime(340, when);
      o.frequency.exponentialRampToValueAtTime(255, when + 0.07);
      g.gain.setValueAtTime(v * 0.6, when);
      g.gain.exponentialRampToValueAtTime(0.001, when + 0.12);
      o.connect(g); g.connect(voiceOut()); o.start(when); o.stop(when + 0.13);
    }
    probe.nodesStarted++;
    probe.synthVoiceCount++;
  }

  function voice(l, li, note, when, v) {
    // v is the shaped velocity in [0,1]; the card scheduler uses raw
    // velocity/127 with no attenuation. Match its staging. Resolution keys on
    // the event's MIDI note first + lane's preferred role second — same shape
    // as the card's pickEntryForNote(note, preferredRole).
    //
    // M044 S06: use the event's note (not lane.note) so Morph mode picks the
    // interpolated sample. Post-engine-readState fix, l.note IS the
    // interpolated note in Morph mode too, but routing the event's note
    // through keeps the audio path robust against future scene/lane drift.
    const role = roleForLaneName(l.name, li);
    if (sampleVoice(note | 0, role, when, v)) return;
    synthVoice(l, when, v);
  }

  // Audible playback driven by _poly_render on a per-Play scratch context.
  // This replaces the earlier laneHitAt/hitVelocity JS re-derivation so what
  // the user hears IS what the plugin plays — probability, mutation, drift,
  // humanize, and timing offsets all flow through the same C++ code the
  // dump path uses. Byte-equivalent with the site card by construction.
  function schedule() {
    if (!playbackCtx || !Module) return;
    const secPerBeat = 60 / TEMPO;
    const deadlinePpq =
      (ctx.currentTime - startAt + PLAYBACK_LOOKAHEAD_SEC) / secPerBeat;
    let safety = 0;
    while (playbackNextPpq < deadlinePpq && safety++ < 256) {
      const end = playbackNextPpq + PLAYBACK_CHUNK_QUARTERS;
      const jumped = playbackRenderIter === 0 ? 1 : 0;
      const count = Module._poly_render(
        playbackCtx,
        playbackNextPpq, end,
        TEMPO, PLAYBACK_SAMPLE_RATE, PLAYBACK_BLOCK_SIZE,
        1, // playing
        0, // looping
        0.0, 0.0,
        jumped,
      );
      if (count > 0) {
        const bufPtr = Module._poly_event_buffer(playbackCtx);
        const base64 = bufPtr >> 3;
        for (let i = 0; i < count; i++) {
          const off = base64 + i * 6;
          const eppq = Module.HEAPF64[off + 0];
          const note = Module.HEAPF64[off + 1] | 0;
          const vel = Module.HEAPF64[off + 2]; // [0, 1] float
          const laneIdx = Module.HEAPF64[off + 5] | 0;
          const inPiece = playsPiece();
          const lane = inPiece ? { name: state.piece.laneNames[laneIdx] || '' } : state.lanes[laneIdx];
          if (!lane) continue;
          const when = Math.max(
            ctx.currentTime + 0.001,
            startAt + eppq * secPerBeat,
          );
          const level = Math.max(0, Math.min(1, vel));
          if (!inPiece) voice(lane, laneIdx, note, when, level);
          else if (!sampleVoice(note, null, when, level)) synthVoice(lane, when, level);
        }
      }
      // M045 S01 T02: drain the emission classification stream every render
      // pass and append to the per-lane ring so the desk overlay sees
      // base/ghost/add/drop entries alongside the audible events.
      drainEmissions(playbackCtx);
      playbackNextPpq = end;
      playbackRenderIter += 1;
    }
  }

  // S12 T03 dump gate. Runs a scratch-context 8-bar render, converts events to
  // NormalizedEvent[], and downloads an SMF. Guarded by dumpFiredThisPage so a
  // debug session with ?dump=1 doesn't spam downloads on repeated Play clicks.
  let dumpFiredThisPage = false;

  // Companion to the SMF dump. Builds a param snapshot from state.lanes (which
  // syncStateFromWasm() has already populated from the C++ engine after
  // applyPreset) so the equivalence spec can compare "what the engine believes
  // this preset says" against the site scheduler's view of the same JSON.
  function buildTryItParams(presetName, presetIdx) {
    const entry = presetsById && presetsById[presetIdx];
    const laneMeta = entry && entry.lanes ? entry.lanes : [];
    return {
      source: 'try-it-engine',
      displayName: presetName,
      engineName: presetName,
      bpm: TEMPO,
      seed: state.seed,
      macros: { ...state.macros },
      lanes: state.lanes.map((l, i) => {
        const meta = laneMeta[i] || {};
        return {
          laneIndex: i,
          noteNumber: l.note,
          roleLabel: (meta.roleLabel || '').toString(),
          role: (meta.role || l.role || '').toString(),
          cycleSteps: l.steps,
          subdivision: l.subdivision,
          stepLen: l.stepLen,
          hits: l.hits,
          rotation: l.rot,
          velocity: l.vel,
          probability: l.prob,
          velocitySpread: l.spread,
          humanizeMs: l.humanize,
          swing: l.swing,
          noteDuration: l.duration,
          driftRate: l.driftRate,
          timingOffsetMs: l.timingOffset,
          mutationRate: l.mutationRate,
          phraseLength: l.phraseLength,
          phraseGap: l.phraseGap,
          phraseOffset: l.phraseOffset,
          tempoMultiplier: l.tempoMultiplier,
          emphasisProb: l.emphasisProb,
          ghostFloor: l.ghost,
          active: !!l.active,
          kotekanSource: l.kotekanSource,
          timeline: !!l.timeline,
        };
      }),
    };
  }

  function fireDumpTryIt() {
    if (dumpFiredThisPage) return;
    if (!Module || !window.PolyDumpMode || !window.PolySmfWriter) return;
    if (!window.PolyDumpMode.isDumpModeEnabled()) return;
    dumpFiredThisPage = true;

    const smf = window.PolySmfWriter;
    const presetIdx = currentPresetIndex >= 0 ? currentPresetIndex : 0;
    const presetName = state.preset || Module.UTF8ToString(Module._poly_preset_name(presetIdx));

    const scratch = Module._poly_create();
    try {
      Module._poly_load_preset(scratch, presetIdx);
      // M043 S14 T03: mirror engineCtx scene state (both grooves + morph +
      // per-lane active) into the scratch so any UI edits — including lane
      // mutes — reach the dump. Same _poly_copy_scenes pattern T02 uses when
      // seeding playbackCtx on Play click. Engine RNG stays fresh (lives on
      // Context, not scenes) so the dump remains deterministic against the
      // preset seed.
      Module._poly_copy_scenes(scratch, engineCtx);
      // M043 S15 T03: _poly_load_preset above resets scratch's macros to the
      // preset's baked values, and _poly_copy_scenes only copies scene grooves
      // (macros live on Context, not Scene). Mirror engineCtx macros into
      // scratch so any UI edit the user made since preset load reaches the
      // dump path. Same 6-macro seed as the T02 Play-click path.
      for (let i = 0; i < 6; i++) {
        Module._poly_set_macro(scratch, i, Module._poly_macro_value(engineCtx, i));
      }

      // 8 bars in 4/4 = 32 quarter notes (poly_render's ppq axis is quarter
      // notes). Render in 1-bar chunks so we never exceed the engine's
      // per-block cap (kMaxEventsPerBlock = 256). The equivalence spec sets
      // `?dumpBeats=N` to override the window; both surfaces then dump over
      // the same interval regardless of the preset's loopBeats.
      const events = [];
      const dumpBeatsOverride =
        (window.PolyDumpMode && window.PolyDumpMode.dumpBeatsOverride
          ? window.PolyDumpMode.dumpBeatsOverride()
          : undefined);
      const totalQuarters = dumpBeatsOverride !== undefined ? dumpBeatsOverride : 32.0;
      const chunkQuarters = 4.0;
      let ppq = 0.0;
      let iter = 0;
      while (ppq < totalQuarters && iter < 64) {
        const end = Math.min(ppq + chunkQuarters, totalQuarters);
        const jumped = iter === 0 ? 1 : 0;
        const count = Module._poly_render(
          scratch,
          ppq, end,
          TEMPO, 44100, 512,
          1,   // playing
          0,   // looping
          0.0, 0.0,
          jumped,
        );
        if (count > 0) {
          const bufPtr = Module._poly_event_buffer(scratch);
          const base64 = bufPtr >> 3; // HEAPF64 index for doubles
          for (let i = 0; i < count; i++) {
            const off = base64 + i * 6;
            const eppq = Module.HEAPF64[off + 0];
            const note = Module.HEAPF64[off + 1];
            const vel = Module.HEAPF64[off + 2];
            const dur = Module.HEAPF64[off + 3];
            const ch = Module.HEAPF64[off + 4];
            // laneIndex at +5 unused for SMF.
            const onTick = Math.round(eppq * smf.TICKS_PER_QUARTER);
            const offTick = Math.round((eppq + dur) * smf.TICKS_PER_QUARTER);
            const clampedNote = Math.max(0, Math.min(127, note | 0));
            // Engine emits NoteEvent.velocity as float in [0, 1] (see
            // engine/include/poly/types.h:38). The C++ SMF writer multiplies
            // by 127 before clamping (smf_writer.cpp:93); mirror that here so
            // Try It dumps are byte-comparable with the site scheduler and
            // don't collapse every note-on into vel=0 note-offs.
            const clampedVel = Math.max(0, Math.min(127, Math.round(vel * 127)));
            const clampedCh = Math.max(0, Math.min(15, ch | 0));
            events.push({ tick: onTick, note: clampedNote, velocity: clampedVel, channel: clampedCh, isOn: true });
            events.push({ tick: offTick, note: clampedNote, velocity: 0, channel: clampedCh, isOn: false });
          }
        }
        ppq = end;
        iter++;
      }

      const bytes = smf.writeSMF(events, TEMPO);
      const slug = window.PolyDumpMode.slugifyPresetName(presetName || 'preset');
      const ts = Date.now();
      smf.downloadSMF(bytes, `dump-tryit-${slug}-${ts}.mid`);
      // Companion params snapshot for the equivalence spec — one .params.json
      // per SMF, same slug/timestamp so the pair is trivially matchable.
      try {
        const params = buildTryItParams(presetName || 'preset', presetIdx);
        window.PolyDumpMode.downloadJson(
          params,
          `dump-tryit-${slug}-${ts}.params.json`,
        );
      } catch (e) {
        console.warn('[wasm-host] params dump failed:', e && e.message);
      }
      console.info(`[wasm-host] dumped ${events.length / 2} events for preset ${presetName}`);
    } finally {
      Module._poly_destroy(scratch);
    }
  }

  async function togglePlay() {
    try {
      if (!ctx) ctx = new (window.AudioContext || window.webkitAudioContext)();
      if (ctx.state === 'suspended') ctx.resume();
    } catch (e) {
      ctx = null;
    }
    if (ctx) ensureAnalyserTap();
    playing = !playing;
    if (playing) {
      // Reset per-run probe fields (missing-role, missing-note, RMS).
      // fallbackActive is NOT reset — it's a one-way sticky flag set by
      // ensureSamplesLoaded when the manifest itself fails to load.
      probe.missingRoles = [];
      probe.missingNotes = [];
      probe.missingRolesFired = false;
      probe.lastError = null;
      // M044 S06 T03: reset synth-voice counter so first-bar-parity gate
      // observes only this Play's synth fires, not accumulated across Plays.
      probe.synthVoiceCount = 0;
      // Allocate a fresh scratch context so Engine RNG/phrase/drift state
      // starts from the preset's canonical seed on every Play click. Then
      // snapshot the full SceneState (both scenes + select + morph amount)
      // from engineCtx into playbackCtx via _poly_copy_scenes. This gives
      // us Morph-mode audible playback (both scenes present, blend follows
      // the UI value) without leaking Engine edit-time counters — those
      // live on Context, not on scenes.
      if (Module) {
        if (playbackCtx) Module._poly_destroy(playbackCtx);
        playbackCtx = Module._poly_create();
        Module._poly_copy_scenes(playbackCtx, engineCtx);
        Module._poly_copy_piece(playbackCtx, engineCtx);
        // M043 S15 T02: _poly_copy_scenes copies scene grooves but not macro
        // values (macros live on Context, not on scenes). Push the current
        // macros so playbackCtx starts from the same resolved state engineCtx
        // has, not from macro defaults.
        for (let i = 0; i < 6; i++) {
          Module._poly_set_macro(playbackCtx, i, Module._poly_macro_value(engineCtx, i));
        }
      }
      playbackNextPpq = 0.0;
      playbackRenderIter = 0;
      // M044 S06 T02: mirror the card scheduler's contract — wait for sample
      // buffers to land before anchoring startAt and starting the scheduler.
      // Previously ensureSamplesLoaded() was fire-and-forget, so the first
      // ~200-500ms of playback fell through to synthVoice() (sine/noise burst)
      // until decodeAudioData resolved. After first Play the promise is cached
      // and resolves synchronously, so this only delays the very first Play.
      if (ctx) {
        try {
          await ensureSamplesLoaded();
        } catch (e) {
          console.warn('[wasm-host] samples decode failed:', e && e.message);
        }
        // User may have clicked Stop during the await. Bail if they did.
        if (!playing) return;
        // Re-anchor startAt to the post-await currentTime so the 60ms
        // lookahead is measured from "buffers ready", not from the click.
        startAt = ctx.currentTime + 0.06;
        schedTimer = setInterval(schedule, 30);
        startRmsSampler();
        // Only now flip the audible/probe.playing flags — this is the point
        // at which the desk animation and note-firing actually begin.
        audible = true;
        probe.playing = true;
      }
      try {
        fireDumpTryIt();
      } catch (e) {
        console.warn('[wasm-host] dump failed:', e && e.message);
      }
    } else {
      audible = false;
      probe.playing = false;
      clearInterval(schedTimer);
      schedTimer = null;
      stopRmsSampler();
      if (Module && playbackCtx) {
        Module._poly_destroy(playbackCtx);
        playbackCtx = 0;
      }
      // M045 S01 T02: emission ring is playback-scoped; clear it on Stop so
      // the desk overlay doesn't linger on stale mutation marks after the
      // scheduler is torn down.
      for (const lane of state.lanes) resetLaneEmissions(lane);
    }
  }

  /* ---------- frame pump ---------- */
  function pump() {
    const t8 = now8();
    // `audible` (not `playing` intent) drives all outward-facing playback
    // signals so the desk animation, pause/play icon, and probe.playing agree
    // on when audio actually starts firing. During the decode window they all
    // read false; once the scheduler starts they all flip true together.
    const convLeft = audible ? (CONV - (Math.floor(t8) % CONV)) % CONV || CONV : CONV;
    const frame = {
      t8,
      playing: audible,
      convLeft,
      lanes: state.lanes.map((l) => {
        const cyc = cyc8(l);
        const tin = Math.floor(t8 % cyc);
        let step;
        if (l.cells) {
          const os = onsets(l);
          step = 0;
          for (let i = os.length - 1; i >= 0; i--)
            if (tin >= os[i]) { step = i; break; }
        } else {
          step = Math.floor(tin / l.stepLen);
        }
        // Mirror the drift the C++ engine already applies to audio
        // (engine.cpp computeDriftedCycleStep) so the viz playhead lands on
        // the same drifted step the engine reads. barPos = t8/8 (2 eighths/
        // quarter * kPpqPerBar(4)). driftOffset feeds ring rotation in ui.js (T03).
        const steps = l.cells ? l.cells.length : l.steps;
        const drift = driftOffset(l, t8 / 8);
        if (steps) step = (((step + drift) % steps) + steps) % steps;
        return { ph: (t8 / cyc) % 1, step, driftOffset: drift };
      }),
    };
    if (state.plays === 'piece')
      frame.piece = JSON.parse(Module.UTF8ToString(Module._poly_piece_position_json(engineCtx, t8 / 2)));
    frameSubs.forEach((cb) => cb(frame));
    requestAnimationFrame(pump);
  }
  requestAnimationFrame(pump);

  // M006/S01: apply a write to the context the UI edits and, while playing,
  // to the one schedule() renders, so an edit is heard without Stop and Play.
  // Re-copying scenes instead would reset the chain to bar 0.
  function forBoth(fn) {
    fn(engineCtx);
    if (playbackCtx) fn(playbackCtx);
  }

  /* ---------- edit handler ---------- */
  function edit(paramId, value, gesture) {
    if (gesture === 'begin') return;

    if (paramId.startsWith('macro.')) {
      const macroNames = ['complexity', 'density', 'syncopation', 'swing', 'tension', 'humanize'];
      const idx = macroNames.indexOf(paramId.slice(6));
      if (idx >= 0) {
        Module._poly_set_macro(engineCtx, idx, value);
        // M043 S15 T02: mirror into playbackCtx so mid-play macro drags reach
        // the audio scheduler on the very next render window. Same shape as
        // the S14 T03 lane-active mirror.
        if (playbackCtx) Module._poly_set_macro(playbackCtx, idx, value);
      }
      syncStateFromWasm();
      emitState();
      return;
    }

    if (paramId === 'scene.morph') {
      // M043 S14 T02: push morph amount into the engine so Morph-mode renders
      // interpolate against the current UI value. Push to the Play scratch too
      // when it exists so audible playback is live-editable, not frozen at
      // whatever value was present at Play time.
      const clamped = Math.max(0, Math.min(1, value));
      state.morph = clamped;
      Module._poly_set_morph(engineCtx, clamped);
      if (playbackCtx) Module._poly_set_morph(playbackCtx, clamped);
      probe.morphAmount = clamped;
      // M044 S06: under SceneSelect::Morph, the engine's read accessors return
      // an interpolated snapshot (readState()). A morph-slider drag can flip
      // the snap-based fields (midiNote, role) at t=0.5, so swap the active
      // lane label caches, re-sync state.lanes, and rebuild the note→sample
      // map. Skipped when select != Morph because morphAmount has no effect
      // on scene A/B playback.
      if (state.scene === 'Morph') {
        activateLabelsForScene('Morph', clamped);
        syncStateFromWasm();
        rebuildSampleSelection();
      }
      emitState();
      return;
    }

    // M044 S07: chain edits are pushed into the WASM engine (engineCtx and any
    // live playbackCtx) so poly_render's chain-driven scene override actually
    // fires during Try It / modal playback. Prior to this, chain state lived
    // JS-side only and enabling did nothing audible.
    if (paramId === 'chain.enabled') {
      state.chain.enabled = value >= 0.5;
      const iv = state.chain.enabled ? 1 : 0;
      Module._poly_set_chain_enabled(engineCtx, iv);
      if (playbackCtx) Module._poly_set_chain_enabled(playbackCtx, iv);
      probe.engineChainEnabled = Module._poly_chain_enabled(engineCtx);
      emitState();
      return;
    }
    if (paramId === 'chain.mode') {
      state.chain.mode = Math.round(value * 2);
      Module._poly_set_chain_mode(engineCtx, state.chain.mode);
      if (playbackCtx) Module._poly_set_chain_mode(playbackCtx, state.chain.mode);
      emitState();
      return;
    }

    const cm = paramId.match(/^chain\.entry\.(\d+)\.(scene|bars)$/);
    if (cm) {
      const ei = parseInt(cm[1]);
      if (ei < state.chain.entryCount) {
        if (cm[2] === 'scene') {
          const sv = Math.round(value * 2);
          state.chain.entries[ei].scene = sv;
          Module._poly_set_chain_entry_scene(engineCtx, ei, sv);
          if (playbackCtx) Module._poly_set_chain_entry_scene(playbackCtx, ei, sv);
        } else {
          const bv = Math.round(value * 31) + 1;
          state.chain.entries[ei].bars = bv;
          Module._poly_set_chain_entry_bars(engineCtx, ei, bv);
          if (playbackCtx) Module._poly_set_chain_entry_bars(playbackCtx, ei, bv);
        }
      }
      emitState();
      return;
    }

    // M006/S02: - Lane / + Lane, normalised as the plugin's kActiveLaneCount.
    if (paramId === 'activeLaneCount') {
      forBoth((c) => Module._poly_set_active_lane_count(c, 1 + Math.round(value * 7)));
      syncStateFromWasm();
      emitState();
      return;
    }

    if (paramId === 'seed') {
      forBoth((c) => Module._poly_set_seed(c, Math.round(value * 999999)));
      syncStateFromWasm();
      emitState();
      return;
    }

    const m = paramId.match(/^lane\.(\d+)\.(.+)$/);
    if (!m) return;
    const laneIdx = parseInt(m[1]);
    const field = m[2];

    const INT_EDITS = {
      note:         v => forBoth((c) => Module._poly_edit_lane_int(c, laneIdx, LaneFieldInt.MidiNote, Math.round(v * 127))),
      channel:      v => forBoth((c) => Module._poly_edit_lane_int(c, laneIdx, LaneFieldInt.MidiChannel, Math.round(v * 16) - 1)),
      velocity:     v => forBoth((c) => Module._poly_edit_lane_int(c, laneIdx, LaneFieldInt.BaseVelocity, Math.round(v * 127))),
      ghostFloor:   v => forBoth((c) => Module._poly_edit_lane_int(c, laneIdx, LaneFieldInt.GhostFloor, Math.round(v * 127))),
      active:       v => {
        const iv = v >= 0.5 ? 1 : 0;
        // M043 S14 T03: mirrored into playbackCtx so mid-play mutes stop audio
        // immediately; M006/S01 routes every lane edit the same way.
        forBoth((c) => Module._poly_edit_lane_int(c, laneIdx, LaneFieldInt.Active, iv));
        console.info(`[wasm-host] lane ${laneIdx} active=${iv}`);
      },
      steps:        v => forBoth((c) => Module._poly_edit_lane_int(c, laneIdx, LaneFieldInt.CycleSteps, Math.round(v * 63) + 1)),
      hits:         v => forBoth((c) => Module._poly_edit_lane_int(c, laneIdx, LaneFieldInt.HitCount, Math.round(v * 64))),
      rotation:     v => forBoth((c) => Module._poly_edit_lane_int(c, laneIdx, LaneFieldInt.Rotation, Math.round(v * 63))),
      subdivision:  v => {
        const subs = [1, 2, 4, 8, 16];
        forBoth((c) => Module._poly_edit_lane_int(c, laneIdx, LaneFieldInt.Subdivision, subs[Math.round(v * 4)] || 4));
      },
      kotekanSource:v => forBoth((c) => Module._poly_edit_lane_int(c, laneIdx, LaneFieldInt.KotekanSource, Math.round(v * 8) - 1)),
      kotekanMode:v => forBoth((c) => Module._poly_edit_lane_int(c, laneIdx, LaneFieldInt.KotekanMode, Math.round(v * 2))),
      kotekanOverlap:v => forBoth((c) => Module._poly_edit_lane_int(c, laneIdx, LaneFieldInt.KotekanOverlap, Math.round(v * 64))),
      timeline:     v => forBoth((c) => Module._poly_edit_lane_int(c, laneIdx, LaneFieldInt.Timeline, v >= 0.5 ? 1 : 0)),
      cellCount:    v => forBoth((c) => Module._poly_edit_lane_int(c, laneIdx, LaneFieldInt.CellCount, Math.round(v * 64))),
      // M006/S02: the UI's norms are fillEveryN / 64 and a 0/1 lock.
      fillEveryN:   v => forBoth((c) => Module._poly_edit_lane_int(c, laneIdx, LaneFieldInt.FillEveryNBars, Math.round(v * 64))),
      seedLock:     v => forBoth((c) => Module._poly_edit_lane_int(c, laneIdx, LaneFieldInt.SeedLocked, v >= 0.5 ? 1 : 0)),
    };

    const FLOAT_EDITS = {
      probability:  v => forBoth((c) => Module._poly_edit_lane_float(c, laneIdx, LaneFieldFloat.Probability, v)),
      emphasisProb: v => forBoth((c) => Module._poly_edit_lane_float(c, laneIdx, LaneFieldFloat.EmphasisProb, v)),
      spread:       v => forBoth((c) => Module._poly_edit_lane_float(c, laneIdx, LaneFieldFloat.VelocitySpread, v)),
      swing:        v => forBoth((c) => Module._poly_edit_lane_float(c, laneIdx, LaneFieldFloat.SwingAmount, v)),
      humanize:     v => forBoth((c) => Module._poly_edit_lane_float(c, laneIdx, LaneFieldFloat.HumanizeMs, v * 50)),
      duration:     v => forBoth((c) => Module._poly_edit_lane_float(c, laneIdx, LaneFieldFloat.NoteDuration, v * 4)),
      mutationRate: v => forBoth((c) => Module._poly_edit_lane_float(c, laneIdx, LaneFieldFloat.MutationRate, v)),
      driftRate:    v => forBoth((c) => Module._poly_edit_lane_float(c, laneIdx, LaneFieldFloat.DriftRate, v * 8 - 4)),
      timingOffset: v => forBoth((c) => Module._poly_edit_lane_float(c, laneIdx, LaneFieldFloat.TimingOffsetMs, v * 40 - 20)),
      phraseLength: v => forBoth((c) => Module._poly_edit_lane_float(c, laneIdx, LaneFieldFloat.PhraseLength, v * v * 968)),
      phraseGap:    v => forBoth((c) => Module._poly_edit_lane_float(c, laneIdx, LaneFieldFloat.PhraseGap, v * v * 968)),
      phraseOffset: v => forBoth((c) => Module._poly_edit_lane_float(c, laneIdx, LaneFieldFloat.PhraseOffset, v * v * 968)),
      tempoMult:    v => forBoth((c) => Module._poly_edit_lane_float(c, laneIdx, LaneFieldFloat.TempoMultiplier, v)),
    };

    if (INT_EDITS[field]) INT_EDITS[field](value);
    else if (FLOAT_EDITS[field]) FLOAT_EDITS[field](value);
    else return;

    syncStateFromWasm();
    emitState();
  }

  // M035 S02 T02: atomic reverse-Euclid MIDI import. Copies the dropped file
  // bytes into the wasm heap and calls the single parse+fit+apply engine export
  // (poly_import_midi), which writes the fitted lane params into the selected
  // scene's lane. Returns true on success, false when the bytes are not a
  // usable metrical SMF / the fit is degenerate / the lane is out of range —
  // the caller leaves the lane untouched (graceful non-MIDI drop handling).
  function importMidi(lane, bytes) {
    if (!Module || !Module._poly_import_midi) return false;
    if (typeof lane !== 'number' || lane < 0) return false;
    if (!bytes || bytes.length === 0) return false;
    const view = bytes instanceof Uint8Array ? bytes : Uint8Array.from(bytes);
    const len = view.length;
    const ptr = Module._malloc(len);
    if (!ptr) return false;
    try {
      Module.HEAPU8.set(view, ptr);
      const ok = Module._poly_import_midi(engineCtx, lane, ptr, len) !== 0;
      // M006/S01: the same bytes into the playing context, so a dropped loop
      // is heard at once; it fits identically, being the same parse.
      if (ok && playbackCtx) Module._poly_import_midi(playbackCtx, lane, ptr, len);
      return ok;
    } finally {
      Module._free(ptr);
    }
  }

  // M035 S03 T02: back out of a fitMidi import. The engine owns the per-lane
  // pre-import LaneSnapshot (armed by poly_import_midi, T01); poly_revert_import
  // restores it and consumes it, returning 1 on restore / 0 when there is no
  // armed snapshot (rejected drop, or a second consecutive revert) or the lane
  // is out of range. The caller leaves the lane untouched on 0.
  function revertImport(lane) {
    if (!Module || !Module._poly_revert_import) return false;
    if (typeof lane !== 'number' || lane < 0) return false;
    const ok = Module._poly_revert_import(engineCtx, lane) !== 0;
    if (ok && playbackCtx) Module._poly_revert_import(playbackCtx, lane);
    return ok;
  }

  // groove-spec M002/S01: a spec replaces the selected scene. The engine decides
  // whether it loads and keeps the groove it replaced; this side keeps what only the
  // page knows about that scene, which is its lane labels and its preset's name.
  let specUndoLabels = null;
  // groove-spec-v2 M003: what the piece is called, which only the page knows.
  let pieceLabel = '';
  let undoPieceLabel = '';

  function playsPiece() {
    return !!Module && !!Module._poly_piece_loaded(engineCtx) && !!Module._poly_piece_chosen(engineCtx);
  }

  function sceneLabels(scene) {
    return scene === 1
      ? { names: laneNamesB, roles: laneRolesB, labels: laneRoleLabelsB, preset: probe.sceneBPreset }
      : { names: laneNamesA, roles: laneRolesA, labels: laneRoleLabelsA, preset: probe.sceneAPreset };
  }

  function setSceneLabels(scene, next) {
    if (scene === 1) {
      laneNamesB = next.names.slice();
      laneRolesB = next.roles.slice();
      laneRoleLabelsB = next.labels.slice();
      probe.sceneBPreset = next.preset;
    } else {
      laneNamesA = next.names.slice();
      laneRolesA = next.roles.slice();
      laneRoleLabelsA = next.labels.slice();
      probe.sceneAPreset = next.preset;
    }
    activateLabelsForScene(state.scene, state.morph);
    // Morph blends two presets, so it keeps the name it already shows.
    if (state.scene !== 'Morph') {
      state.preset = state.scene === 'B' ? probe.sceneBPreset : probe.sceneAPreset;
      probe.currentPreset = state.preset;
    }
    probe.laneRoleLabels = laneRoleLabels.slice();
  }

  function specResult(actionName, ok, detail) {
    const result = { ok, action: actionName, name: '', scene: '', piece: false, laneNames: [], notices: [], refusals: [], ...detail };
    window.dispatchEvent(new CustomEvent('polySpecResult', { detail: result }));
  }

  // The piece as the page shows it. Read when it changes: it is long.
  function readPiece() {
    state.piece = JSON.parse(Module.UTF8ToString(Module._poly_piece_json(engineCtx)));
    if (state.piece) state.piece.label = pieceLabel;
  }

  // Where the piece starts and whether it repeats, in the engine that is edited and the one
  // that is heard. A song is always in 4/4 here.
  function setPiecePlayback(bar, repeat) {
    const start = Math.min(9999, Math.max(1, Math.trunc(bar) || 1));
    state.pieceStart = { bar: start, ppq: (start - 1) * 4, repeat };
    Module._poly_set_piece_playback(engineCtx, start, 4, repeat ? 1 : 0);
    if (playbackCtx) Module._poly_set_piece_playback(playbackCtx, start, 4, repeat ? 1 : 0);
  }

  // The scene has changed, or the piece if it is -1: give it to the playing engine,
  // whichever scene its chain has it on, and show it.
  function specSceneChanged(scene) {
    if (playbackCtx) {
      if (scene >= 0) Module._poly_copy_scene(playbackCtx, engineCtx, scene);
      Module._poly_copy_piece(playbackCtx, engineCtx); // or the choice, which may have changed
    }
    syncStateFromWasm();
    rebuildSampleSelection();
    ensureSamplesLoaded();
    emitState();
  }

  function loadSpec(bytes, fileName) {
    const text = (ptr) => Module.UTF8ToString(ptr);
    const list = (count, read) => Array.from({ length: count }, (_, i) => read(i));
    const name = typeof fileName === 'string' ? fileName : '';
    const view = bytes instanceof Uint8Array ? bytes : Uint8Array.from(bytes || []);
    // One byte past the limit is enough for the engine to refuse it. The heap cannot
    // grow, and running out of it stops the engine, so a big file never gets there.
    const size = Math.min(view.length, Module._poly_spec_max_bytes() + 1);
    const ptr = Module._malloc(Math.max(size, 1));
    Module.HEAPU8.set(view.subarray(0, size), ptr);
    const ok = Module._poly_load_spec(engineCtx, ptr, size) !== 0;
    Module._free(ptr);
    if (!ok) {
      specResult('load', false, {
        name,
        refusals: list(Module._poly_spec_refusal_count(engineCtx), (i) => ({
          kind: text(Module._poly_spec_refusal_kind(engineCtx, i)),
          reason: text(Module._poly_spec_refusal_reason(engineCtx, i)),
          lane: text(Module._poly_spec_refusal_lane(engineCtx, i)),
          line: Module._poly_spec_refusal_line(engineCtx, i),
          column: Module._poly_spec_refusal_column(engineCtx, i),
        })),
      });
      return;
    }
    const scene = Module._poly_spec_undo_scene(engineCtx);
    const notices = list(Module._poly_spec_notice_count(engineCtx), (i) => text(Module._poly_spec_notice(engineCtx, i)));
    if (scene < 0) {
      undoPieceLabel = pieceLabel;
      pieceLabel = name.replace(/\.[^.]*$/, '') || 'Groove spec';
      readPiece();
      specSceneChanged(scene);
      specResult('load', true, { name, piece: true, laneNames: state.piece.laneNames, notices });
      return;
    }
    const names = list(Module._poly_active_lane_count(engineCtx),
      (i) => text(Module._poly_spec_lane_name(engineCtx, i)) || `Lane ${i + 1}`);
    specResult('load', true, { name, notices, ...grooveReplaced(scene, names, name.replace(/\.[^.]*$/, '') || 'Groove spec') });
  }

  // The engine has put a groove in a scene. Gives that scene its labels, keeps the old ones
  // for undoSpec, and says what a result needs.
  function grooveReplaced(scene, names, label) {
    specUndoLabels = { ...sceneLabels(scene), presetIndex: currentPresetIndex };
    currentPresetIndex = -1;
    // No sample labels: the engine gave each lane its note, and the note picks the sample.
    setSceneLabels(scene, { names, roles: names.map(() => 'Custom'), labels: [], preset: label });
    specSceneChanged(scene);
    return { scene: scene === 1 ? 'B' : 'A', laneNames: names };
  }

  function copyPassage(passage, sceneName) {
    const scene = sceneName === 'B' ? 1 : 0;
    if (!Module._poly_copy_passage(engineCtx, passage, scene)) return;
    if (playbackCtx) Module._poly_action_select_scene(playbackCtx, scene);
    state.scene = scene === 1 ? 'B' : 'A';
    const { name } = state.piece.passages[passage];
    specResult('copy', true, { name, ...grooveReplaced(scene, state.piece.laneNames.slice(), `${pieceLabel}: ${name}`) });
  }

  function undoSpec() {
    const scene = Module._poly_spec_undo_scene(engineCtx);
    if (!Module._poly_undo_spec(engineCtx)) {
      specResult('undo', false, {});
      return;
    }
    if (scene < 0) {
      pieceLabel = undoPieceLabel;
      readPiece();
      specSceneChanged(scene);
      specResult('undo', true, { piece: true });
      return;
    }
    currentPresetIndex = specUndoLabels.presetIndex;
    setSceneLabels(scene, specUndoLabels);
    specUndoLabels = null;
    specSceneChanged(scene);
    specResult('undo', true, { scene: scene === 1 ? 'B' : 'A' });
  }

  /* ---------- action handler ---------- */
  function action(name, payload = {}) {
    // M044 S06: set by selectScene when preferredRolesByNote must be rebuilt
    // against post-select lane data. Consumed after the dispatch-tail
    // syncStateFromWasm so the rebuild sees the fresh state.lanes.
    let needsSampleRebuild = false;
    switch (name) {
      case 'togglePlay':
        togglePlay();
        return;
      case 'toggleStep':
        forBoth((c) => Module._poly_action_toggle_step(c, payload.lane, payload.step));
        break;
      case 'setEuclid':
        forBoth((c) => Module._poly_action_set_euclid(
          c, payload.lane,
          payload.steps ?? -1, payload.hits ?? -1, payload.rotation ?? 0
        ));
        break;
      case 'fitMidi': {
        // M035 S02 T02: drop a .mid onto a lane -> populate it from the
        // reverse-Euclid fit. Unparseable / non-MIDI drops leave the lane
        // untouched and skip the state sync so the UI does not flicker
        // (unknown-message-drop contract, bridge-schema.md).
        const ok = importMidi(payload.lane, payload.bytes);
        if (!ok) {
          console.warn('[wasm-host] fitMidi: dropped file is not a usable MIDI loop; lane unchanged');
          return;
        }
        console.info(`[wasm-host] fitMidi: imported loop into lane ${payload.lane}`);
        break;
      }
      case 'revertImport': {
        // M035 S03 T02: restore the lane to its pre-import parameters from the
        // engine-side snapshot. A no-op revert (no armed snapshot / bad lane)
        // leaves the lane untouched and skips the state sync so the UI does not
        // flicker (unknown-message-drop contract, bridge-schema.md).
        const ok = revertImport(payload.lane);
        if (!ok) {
          console.warn('[wasm-host] revertImport: no import to revert on lane', payload.lane);
          return;
        }
        console.info(`[wasm-host] revertImport: restored lane ${payload.lane} to its pre-import parameters`);
        break;
      }
      case 'loadSpec':
        loadSpec(payload.bytes, payload.name);
        return;
      case 'undoSpec':
        undoSpec();
        return;
      case 'copyPassage':
        copyPassage(payload.passage, payload.scene);
        return;
      case 'setCells': {
        if (payload.cells) {
          const buf = Module._malloc(payload.cells.length * 4);
          for (let i = 0; i < payload.cells.length; i++)
            Module.HEAP32[(buf >> 2) + i] = payload.cells[i];
          forBoth((c) => Module._poly_action_set_cells(c, payload.lane, buf, payload.cells.length));
          Module._free(buf);
        } else {
          forBoth((c) => Module._poly_action_clear_cells(c, payload.lane));
        }
        break;
      }
      case 'setFixedStep':
        forBoth((c) => Module._poly_action_set_fixed_step(c, payload.lane, payload.step, payload.on ? 1 : 0));
        break;
      case 'setMicroTiming':
        forBoth((c) => Module._poly_action_set_micro_timing(c, payload.lane, payload.step, payload.ms));
        break;
      case 'setEnvelope':
        if (payload.envelope === null) {
          forBoth((c) => Module._poly_action_remove_envelope(c, payload.lane, payload.index));
        } else {
          const targetIdx = ENV_TARGETS.indexOf(payload.envelope.target);
          forBoth((c) => Module._poly_action_set_envelope(
            c, payload.lane, payload.index,
            targetIdx >= 0 ? targetIdx : 0,
            payload.envelope.period, payload.envelope.depth,
            payload.envelope.on ? 1 : 0
          ));
        }
        break;
      case 'selectScene': {
        // M043 S14 T01: push selection into the engine so subsequent renders
        // and edits act on the correct scene. 0 = A, 1 = B, 2 = Morph (matches
        // poly::SceneSelect ordinal). probe.currentPreset flips to the
        // newly-active scene so control-audit can observe the switch.
        state.scene = payload.scene === 'Morph' ? 'Morph' : (payload.scene === 'B' ? 'B' : 'A');
        const sceneOrdinal = state.scene === 'B' ? 1 : (state.scene === 'Morph' ? 2 : 0);
        Module._poly_action_select_scene(engineCtx, sceneOrdinal);
        // M043 S14 T02: mirror selection into the Play scratch so switching
        // scenes while Play is active flips the audible source without
        // needing to stop/start playback.
        if (playbackCtx) Module._poly_action_select_scene(playbackCtx, sceneOrdinal);
        if (state.scene === 'A') {
          state.preset = probe.sceneAPreset;
          probe.currentPreset = probe.sceneAPreset;
        } else if (state.scene === 'B') {
          state.preset = probe.sceneBPreset;
          probe.currentPreset = probe.sceneBPreset;
        }
        // M044 S06: swap active laneNames/laneRoles to match the newly-selected
        // scene (or the snap point in Morph mode) so the desk labels stay in
        // step with the audible lanes. Refresh preferredRolesByNote too:
        // syncStateFromWasm at the end of dispatch() will repopulate
        // state.lanes; queue a rebuild for immediately after.
        activateLabelsForScene(state.scene, state.morph);
        needsSampleRebuild = true;
        forBoth((c) => Module._poly_choose_piece(c, 0)); // a person who picks a scene wants to hear it
        console.info(`[wasm-host] scene → ${state.scene}`);
        break;
      }
      case 'choosePiece':
        if (!state.piece) return;
        forBoth((c) => Module._poly_choose_piece(c, 1));
        needsSampleRebuild = true;
        break;
      case 'setPieceStart':
        setPiecePlayback(payload.bar, state.pieceStart.repeat);
        break;
      case 'setPieceRepeat':
        setPiecePlayback(state.pieceStart.bar, !!payload.on);
        break;
      case 'chainAddEntry':
        // M044 S07: mirror the JS shadow into the engine so playback picks up
        // the new entry. kMaxChainEntries = 16 on the engine side.
        if (state.chain.entryCount < 16) {
          state.chain.entries.push({ scene: 0, bars: 4 });
          state.chain.entryCount++;
          Module._poly_chain_add_entry(engineCtx, 0, 4);
          if (playbackCtx) Module._poly_chain_add_entry(playbackCtx, 0, 4);
          probe.engineChainEntryCount = Module._poly_chain_entry_count(engineCtx);
        }
        break;
      case 'chainRemoveEntry': {
        const ci = payload.index;
        if (ci >= 0 && ci < state.chain.entryCount) {
          state.chain.entries.splice(ci, 1);
          state.chain.entryCount--;
          Module._poly_chain_remove_entry(engineCtx, ci);
          if (playbackCtx) Module._poly_chain_remove_entry(playbackCtx, ci);
          probe.engineChainEntryCount = Module._poly_chain_entry_count(engineCtx);
        }
        break;
      }
      case 'applyPreset':
        applyPreset(payload.index ?? -1);
        break;
      case 'setTempo': {
        const bpm = Number(payload.bpm);
        if (Number.isFinite(bpm) && bpm >= 20 && bpm <= 300) {
          TEMPO = bpm;
          state.tempo = bpm;
        }
        break;
      }
      case 'setLaneName': {
        // M006/S03: lane names are host-side labels in the browser, kept per
        // scene. The same 1-15 character rule as the native bridge and the mock
        // host; anything else is dropped silently.
        const nm = typeof payload.name === 'string' ? payload.name : '';
        const lane = payload.lane;
        if (nm.length < 1 || nm.length > 15 || !(lane >= 0 && lane < 8)) return;
        const toB = state.scene === 'B' || (state.scene === 'Morph' && (state.morph ?? 0) >= 0.5);
        const names = toB ? laneNamesB : laneNamesA;
        names[lane] = nm;
        activateLabelsForScene(state.scene, state.morph);
        break;
      }
      case 'manualFill':
        // M006/S02: Fill Now makes the next render pass of the playing
        // context a fill, as the plugin's kFillManualTrigger does.
        Module._poly_trigger_manual_fill(playbackCtx || engineCtx);
        break;
      case 'setAccent':
        forBoth((c) => Module._poly_action_set_accent(c, payload.lane, payload.step, payload.value));
        break;
      case 'setNoteMap': {
        const ni = payload.note;
        if (ni >= 0 && ni < 128) state.noteMap[ni] = Math.max(0, Math.min(127, payload.output));
        break;
      }
      case 'resetNoteMap':
        state.noteMap = identityNoteMap();
        break;
      case 'exportRequest':
        console.info('[wasm-host] exportRequest — web mode, no-op');
        break;
      case 'setCaptureBars':
        // G07: kCaptureLength is a native capture-window param. Web mode has no
        // MIDI capture buffer (no capState/capBars in the frame), so this is a
        // graceful no-op — mirrored here only to keep the action off the
        // unknown-action path. The native bridge (web_ui_view.cpp) is authoritative.
        console.info('[wasm-host] setCaptureBars — web mode, no capture buffer, no-op');
        break;
      default:
        console.warn('[wasm-host] unknown action', name, payload);
        return;
    }
    syncStateFromWasm();
    if (needsSampleRebuild) rebuildSampleSelection();
    if (name !== 'togglePlay') emitState();
  }

  async function loadPresetsJson() {
    // Same file the site card scheduler consumes — served from
    // site/public/webui/presets.json (dev) and copied there by copy-webui
    // (build). Fetch relative to the current document so a mounted /poly base
    // path resolves correctly.
    try {
      const url = new URL('./presets.json', location.href).href;
      const res = await fetch(url);
      if (!res.ok) throw new Error(`HTTP ${res.status}`);
      const parsed = await res.json();
      if (!Array.isArray(parsed.presets)) throw new Error('presets array missing');
      presetsById = {};
      for (const p of parsed.presets) presetsById[p.index] = p;
      presetCategories = Array.isArray(parsed.categories) ? parsed.categories.slice() : [];
      console.info(`[wasm-host] loaded ${parsed.presets.length} presets (schemaVersion ${parsed.schemaVersion})`);
    } catch (e) {
      console.warn('[wasm-host] presets.json load failed; falling back to engine-only lane labels:', e.message);
      presetsById = null;
      presetCategories = [];
    }
  }

  /* ---------- initialization ---------- */
  async function initWasmHost(wasmModule) {
    Module = wasmModule;
    engineCtx = Module._poly_create();
    // M043 S14 T02 spec hook. The scene-morph and control-audit tests need
    // to reach the raw WASM handles to render short scratch windows and
    // inspect engine-side state directly; this is the only place they're
    // available. Not part of the public host contract — do not consume from
    // ui.js or bridge code.
    window.__polyModule = Module;
    window.__polyEngineCtx = engineCtx;
    // central-africa M006/S01: the context schedule() renders, recreated on
    // every Play. A getter, so tests read the live handle rather than a copy
    // taken before the first Play.
    Object.defineProperty(window, '__polyPlaybackCtx', {
      get: () => playbackCtx,
      configurable: true,
    });
    // M045 S01 T02: browser-console inspection hook. Returns a shallow copy of
    // state with each lane's emissions ring rewritten in oldest→newest order,
    // filtering out unwritten slots. Not consumed by ui.js — debug only.
    window.__polyState = () => ({
      ...state,
      lanes: state.lanes.map((l) => ({
        ...l,
        emissions: readEmissionsOrdered(l),
      })),
    });

    await loadPresetsJson();

    const presetCount = Module._poly_preset_count();
    state.presets = [];
    for (let i = 0; i < presetCount; i++) {
      const jsonEntry = presetsById && presetsById[i];
      state.presets.push({
        name: Module.UTF8ToString(Module._poly_preset_name(i)),
        description: Module.UTF8ToString(Module._poly_preset_description(i)),
        category: jsonEntry && typeof jsonEntry.category === 'string' ? jsonEntry.category : '',
      });
    }
    state.categories = presetCategories.slice();

    applyPreset(9);
    syncStateFromWasm();

    window.PolyWasmHost = {
      schemaVersion: window.POLY_SCHEMA_VERSION,
      // M006/S03: the browser plays its own samples, so MIDI mapping, capture,
      // channels and note length have nothing to act on here.
      capabilities: {
        canExport: false,
        canMapNotes: false,
        canCapture: false,
        canRouteChannels: false,
        canSetDuration: false,
        canLoadSpec: true,
      },
      getState: () => state,
      onState: (cb) => stateSubs.push(cb),
      edit,
      action,
      onFrame: (cb) => frameSubs.push(cb),
      _pushState: emitState,
      setAsyncMode: (enabled) => { asyncMode = !!enabled; pendingPush = false; },
      flushState,
      hasPendingPush: () => pendingPush,
      // M045 S01 T03: per-lane emission read for the desk overlay. Ordered
      // oldest→newest; excludes unwritten ring slots. Empty when playback is
      // stopped (ring is reset in togglePlay).
      getLaneEmissions: (li) => readEmissionsOrdered(state.lanes[li]),
      // S11 T06: cross-surface consistency accessor. Returns the same shape
      // the site card exposes via __polyPatterns.resolvePreset — engine name
      // plus per-lane {noteNumber, roleLabel}. Sourced from presetsById (the
      // shared presets.json) so both surfaces agree on structure by definition.
      getResolvedPreset: () => {
        if (currentPresetIndex === -1 || !presetsById) {
          return { engineName: '', lanes: [] };
        }
        const entry = presetsById[currentPresetIndex];
        if (!entry) return { engineName: '', lanes: [] };
        return {
          engineName: entry.name || state.preset || '',
          lanes: (entry.lanes || []).map((l) => ({
            noteNumber: l.noteNumber,
            roleLabel: l.roleLabel,
          })),
        };
      },
    };

    return window.PolyWasmHost;
  }

  window.initPolyWasmHost = initWasmHost;
})();
