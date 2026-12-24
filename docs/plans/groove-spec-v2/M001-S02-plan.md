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

**Files:** modify `webui/ui.js`, `webui/ui.css`, `webui/tests/interaction.spec.mjs`,
`webui/tests/spec-load.spec.mjs`, `tests/host/groove_spec_host_tests.cpp`, `docs/ui-guide.md`,
`CHANGELOG.md`.

**Consumes:** S01's strengths: 1 and 0.5 for two levels; 1, 2/3 and 1/3 for three.

1. `webui/tests/interaction.spec.mjs`: replace the test that one click removes a full accent.
   Expect clicks from off to send 1, 0.75, 0.5, 0.25 and 0. Expect 2/3 to step to 0.5. Expect
   Shift-click, Delete and Backspace to send 0. Expect five presses of Space, and of Enter, with no
   other key between them, to do what five clicks do: the button must keep the keyboard's focus
   when the page redraws. Expect the names "Accent step 5, 50%" and "Accent step 5, off". Expect
   the filled height to be the strength's share of the button's.
2. `webui/tests/spec-load.spec.mjs`: load two levels in the real engine, read 100% and 50% from the
   page, open and close the lane, play, and find the strengths unchanged.
3. `tests/host/groove_spec_host_tests.cpp`: send `setAccent` with 0.5 through the plugin's page
   interface, and find velocity 94 in its notes for a hit at velocity 80.
4. Run them and see the browser tests fail. The host test may pass at once, since the plugin
   already takes a fraction; then see it fail with 1 sent in place of 0.5.
5. `webui/ui.js`: write `nextAccent(value)`, which gives 1 for 0 and otherwise the largest of 0.75,
   0.5, 0.25 and 0 that is below `value` by more than 0.001. Give each button its strength as the
   style property `--strength` and in its name. Handle Shift-click, Delete and Backspace. When
   `buildPanes` redraws a lane whose accent button has the focus, focus the same step again without
   scrolling. Change the hint to say what a click, Shift-click and Delete do.
6. `webui/ui.css`: fill the button from the bottom to `--strength`, in place of the solid colour.
7. See the tests pass. Look at a lane with all four strengths in both themes.
8. Describe the strengths in the UI guide and the changelog.
9. Run every token. Close GV04 and the slice. Commit.
