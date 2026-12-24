# M003/S03 — Poly reads version 2 of the language

**Slice:** M003/S03 in `docs/plans/groove-spec/ledger.md`
**Rows:** PS27
**Requirements:** `groove-spec-performance` in `openspec/changes/play-groove-specs/`: *Declared
capabilities*, *Refusal instead of approximation*
**Classification:** mechanical; the assessment that led to it is in `M003-decisions.md`

## Task status

- [ ] 1. The pin moves to `v2.1.0`, and long names are refused

## Definition of Done

Copied verbatim from the slice:

- [ ] The library is pinned at the commit `v2.1.0` names
- [ ] In the browser, a small file with a very long name is refused with its place, and the
      engine still plays
- [ ] Every groove-spec case that performs either plays exactly in Poly, or is refused for a
      pulse, a number of accent levels or an arrangement that Poly does not declare

## Validation

| Token | Command |
|---|---|
| `format` | `pre-commit run --all-files` |
| `unit` | `cmake --build build --config Release --parallel && ctest --test-dir build --build-config Release --output-on-failure` |
| `webui-e2e` | `npm --prefix webui test` |
| `e2e` | `bash scripts/site-verify-local.sh` |
| `guards` | `bash scripts/check-guards.sh` |
| `doc-discipline` | `bash scripts/check-doc-discipline.sh` |

`e2e` rebuilds the engine over the committed copies. This slice changes the engine, so its pair is
committed once; after any later `e2e`, restore it with `git checkout HEAD --
webui/poly_engine.js webui/poly_engine.wasm`.

## Names used throughout

- The commit `v2.1.0` names: `3998d39593f1bcba069e9cada3b5d83adc9b32cd`, not the tag object
- `groovespec::Hits::levels`, which replaces `accented`: 0 for a plain hit, 1 for the strongest

## Task 1 — The pin moves to `v2.1.0`, and long names are refused

**Files:** modify `CMakeLists.txt`, `engine/src/groove_spec.cpp`,
`tests/groove_spec_conformance_tests.cpp`, `tests/wasm_api_spec_tests.cpp`,
`webui/tests/spec-engine.spec.mjs`, `webui/poly_engine.js`, `webui/poly_engine.wasm`,
`docs/groove-spec-parameters.md`, `openspec/changes/play-groove-specs/`.

1. Browser test: load a file of 32 KB with a pattern name of 16,000 characters. Expect one refusal
   with its line and column, then the same notes as before. See it fail on the committed engine.
2. Move the pin. Read `levels` where the loader read `accented`. Make the declaration
   `capabilitiesVersion` 2 with one accent level and no arrangement.
3. Conformance test: take the cases with `passages` as well as those with `lanes`. Expect a refusal
   exactly where a lane has another pulse or more than one accent level, or the document has an
   arrangement. Compare a lane whose name was shortened by its position. Count both outcomes. The
   README's documents follow the same rule. Break the rule once to see the test fail.
4. Where the loader's own tests use an empty version 2 document as unsupported, use version 3.
5. Rebuild the browser's engine, and see the browser test pass.
6. Say in the parameters page what Poly does with version 2, and correct the version named in the
   change's documents. Add a scenario for each new refusal.
7. Run every token. Close the row and the slice. Commit.
