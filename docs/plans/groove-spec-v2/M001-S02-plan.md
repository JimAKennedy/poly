# M001/S02 — The editor shows and sets four strengths

**Slice:** M001/S02 in `docs/plans/groove-spec-v2/ledger.md`
**Rows:** GV04
**Requirements:** `groove-spec-loading` in
`openspec/changes/play-groove-spec-arrangements/`: *Accent strengths are shown and set*
**Classification:** bounded; the design was approved on 2026-12-24, in `M001-decisions.md`

## Task status

- [ ] 1. An accent button shows its strength and steps through four

## Definition of Done

Copied verbatim from the slice:

- [ ] A major and a minor accent look different without relying on colour alone
- [ ] Mouse and keyboard step an accent through four strengths and off, in the preview and the
      plugin
- [ ] A loaded strength changes only when a person changes it
- [ ] The UI guide and the changelog describe the strengths

## Validation

| Token | Command |
|---|---|
| `format` | `pre-commit run --all-files` |
| `unit` | `cmake --build build --config Release --parallel && ctest --test-dir build --build-config Release --output-on-failure` |
| `webui-e2e` | `npm --prefix webui test` |
| `e2e` | `bash scripts/site-verify-local.sh` |
| `guards` | `bash scripts/check-guards.sh` |
| `doc-discipline` | `bash scripts/check-doc-discipline.sh` |

`e2e` rebuilds the engine over the committed copies. This slice does not change the engine, so
restore them afterwards with `git checkout HEAD -- webui/poly_engine.js webui/poly_engine.wasm`.

## Task 1 — An accent button shows its strength and steps through four

**Files:** modify `webui/ui.js`, `webui/ui.css`, `webui/bridge.schema.json`,
`webui/tests/interaction.spec.mjs`, `webui/tests/spec-load.spec.mjs`,
`tests/host/groove_spec_host_tests.cpp`, `docs/ui-guide.md`, `CHANGELOG.md`.

**Consumes:** S01's strengths, (*v* − 64) / (0.6 × 63) for *v* of 110, 90, 80 and 72: about 1.217,
0.688, 0.423 and 0.212. They are numbered 1 to 4, 1 the strongest.

1. `webui/tests/interaction.spec.mjs`: replace the test that one click removes a full accent.
   Expect clicks from off to send strengths 1, 2, 3, 4 and then 0. Expect an accent of 1.0, which
   earlier projects and presets hold, to show as 1 and step to 2. Expect Shift-click, Delete and
   Backspace to send 0. Expect five presses of Space, and of Enter, with no other key between them,
   to do what five clicks do: the button must keep the keyboard's focus when the page redraws.
   Expect the names "Accent step 5, strength 2 of 4" and "Accent step 5, off". Expect the filled
   heights of strengths 1 to 4 to fall.
2. `webui/tests/spec-load.spec.mjs`: load four levels in the real engine, read 1 to 4 from the page,
   open and close the lane, play, and find the strengths unchanged. Step one accent round to each
   strength, and find each equal to the one the engine loaded.
3. `tests/host/groove_spec_host_tests.cpp`: send `setAccent` with strength 1 through the plugin's
   page interface, and find velocity 110 in its notes for a hit at velocity 64.
4. Run them and see the browser tests fail. The host test may pass at once, since the plugin
   already takes a fraction; then see it fail with another strength sent.
5. `webui/ui.js`: hold the four strengths. The level shown is the nearest strength's, and 0 is off.
   A click gives the next level's strength, or 0 after 4. Put the level in the button's name, its
   tooltip and a `data-level` attribute. Handle Shift-click, Delete and Backspace. When
   `buildPanes` redraws a lane whose accent button has the focus, focus the same step again without
   scrolling. Change the hint to say what a click, Shift-click and Delete do.
6. `webui/ui.css`: fill the button from the bottom, by level, in place of the solid colour.
7. `webui/bridge.schema.json`: allow `setAccent` up to 1.25, which is `kMaxAccent`.
8. See the tests pass. Look at a lane with all four strengths in both themes.
9. Describe the strengths in the UI guide and the changelog.
10. Run every token. Close GV04 and the slice. Commit.
