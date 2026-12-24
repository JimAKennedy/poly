# M003/S01 — The plugin loads the same file with the same result

**Slice:** M003/S01 in `docs/plans/groove-spec/ledger.md`
**Rows:** PS24, PS28
**Requirements:** `groove-spec-loading` in `openspec/changes/play-groove-specs/`: *Loading a file
in the plugin*, *Refusals are shown in words*, *One step back*
**Classification:** architectural; the approved design is `M003-S01-design.md`

## Task status

- [x] 1. The audio thread takes a whole scene at once
- [x] 2. Choosing a preset keeps every lane
- [ ] 3. The controller loads a spec and goes back
- [ ] 4. The editor offers it, and both surfaces agree

## Definition of Done

Copied verbatim from the slice:

- [ ] The plugin loads a spec, shows refusals and goes back through the same interface as
      the preview
- [ ] For every document in a shared set, the preview and the plugin hold the same groove
      or show the same reasons
- [ ] After a load, the audio thread plays the new groove without a block that mixes old
      and new lanes
- [ ] Choosing any factory preset in the plugin gives the audio thread every lane of it

## Validation

| Token | Command |
|---|---|
| `format` | `pre-commit run --all-files` |
| `unit` | `cmake --build build --config Release --parallel && ctest --test-dir build --build-config Release --output-on-failure` |
| `rt-safety` | `bash scripts/check-realtime-safety.sh` |
| `webui-e2e` | `npm --prefix webui test` |
| `guards` | `bash scripts/check-guards.sh` |
| `doc-discipline` | `bash scripts/check-doc-discipline.sh` |

## Names used throughout

- Message `SceneUpdate`: integer `scene` (0 is A, 1 is B) and binary `groove`, a whole
  `GrooveState`
- `PolyProcessor::sceneSlots_`, two `HostToRTSlot<GrooveState>`; `scene` in the drop and applied
  counters
- `PolyControllerBase::sendScene(int scene)`, `loadSpec(std::string_view document, const
  std::string& fileName)`, `undoSpec()`; the last two return the engine's outcome
- Pushed message `specResult`, which `plugin-host.js` turns into `polySpecResult`
- `tests/fixtures/groove-spec-set.json` and `tests/fixtures/groove-spec-set.expected.json`

## Task 1 — The audio thread takes a whole scene at once

**Files:** modify `plugin/source/processor.h`, `plugin/source/processor.cpp`,
`plugin/source/controller_base.h`, `plugin/source/controller_base.cpp`,
`tests/host/host_tests.cpp`.

1. Host tests: with the old groove playing at extreme macros, send a scene between two blocks and
   compare every later block with a processor that only ever had the new groove; the same with a
   chain playing; scenes A then B with no block between, both kept; `setState` after a waiting
   update wins over it; a message with a wrong size or scene changes nothing. See them fail.
2. Add the slots, the message and `sendScene`. The audio thread copies the groove in after the
   whole-state slot and before the per-lane slots, and snaps the macros. `setState` marks a waiting
   update as superseded without touching the slot's reader side from the host thread.
3. Run the tokens. Commit.

## Task 2 — Choosing a preset keeps every lane

**Files:** modify `plugin/source/webui/web_ui_view.cpp`, `plugin/source/controller_base.h`,
`plugin/source/controller_base.cpp`, `tests/host/host_tests.cpp`.

1. Host test: for every factory preset, and for Init, do what the editor does with no block
   between, then compare all of the processor's scene with the preset's. The messages the editor
   sends move into one controller function so the test runs the same code. See it fail with the
   per-lane messages.
2. Send the scene instead of the per-lane messages.
3. Run the tokens. Close PS28. Commit.

## Task 3 — The controller loads a spec and goes back

**Files:** modify `plugin/source/controller_base.h`, `plugin/source/controller_base.cpp`,
`tests/host/host_tests.cpp`; create the two fixture files.

1. Write the shared set: the README's groove, *Psappha*, every operator, long names, drum names, no
   lanes, a meter, and each kind of refusal. Write the expected file from the engine, and check the
   README's groove and *Psappha* in it by hand against groove-spec.
2. Host tests: each document through the controller gives the expected groove, names, notices or
   refusals; the notes the plugin renders equal the engine's own; a refusal sends nothing; Morph is
   refused; every parameter the host reads equals the groove; the host is told that values changed
   and the project needs saving, and receives no edit; going back restores groove, names and label,
   but not names a preset has changed since; a file name of 300 characters survives save and
   restore. See them fail.
3. Share the parameter code with `setComponentState` rather than copying it. Run the tokens. Commit.

## Task 4 — The editor offers it, and both surfaces agree

**Files:** modify `plugin/source/webui/web_ui_view.h`, `plugin/source/webui/web_ui_view.cpp`,
`plugin/source/webui/bridge_serialization.h`, `plugin/source/webui/bridge_serialization.cpp`,
`webui/plugin-host.js`, `webui/ui.js`, `webui/host-iface.js`, `webui/bridge.schema.json`,
`webui/bridge-schema.md`, `webui/README.md`, `tests/bridge_contract_tests.cpp`, `webui/tests/`.

1. Contract tests: both actions have a C++ handler; the `specResult` JSON parses with quotes,
   backslashes, line breaks and `</script>` in a name and a reason. Browser tests: embedded, the
   button shows, a chosen file sends `loadSpec`, a pushed result fills the panel, and Go back sends
   `undoSpec`; the preview gives the expected file's result for every document in the shared set.
   See them fail.
2. Build it. A payload of the wrong shape is dropped, as for every action.
3. Build the plugin and run pluginval through the pre-push gate. Run every token. Close PS24 and
   the slice. Commit.
