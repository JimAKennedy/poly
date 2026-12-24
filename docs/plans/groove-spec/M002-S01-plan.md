# M002/S01 — The WebAssembly engine loads a spec and can go back

**Slice:** M002/S01 in `docs/plans/groove-spec/ledger.md`
**Rows:** PS17, PS18, PS19, PS20
**Requirements:** in `openspec/changes/play-groove-specs/`: `groove-spec-performance`,
*Untrusted documents are bounded*; `groove-spec-loading`, *One step back*, *Loading replaces the
active scene only* and *A refused file changes nothing*
**Classification:** architectural; the approved design is `M002-S01-design.md`

## Task status

- [x] 1. The loader refuses a document that is too large
- [ ] 2. The engine loads, refuses and goes back
- [ ] 3. The page and the committed engine carry it

## Definition of Done

Copied verbatim from the slice:

- [ ] The WebAssembly engine loads a document from bytes, returning the groove's lane
      names and notices or every refusal
- [ ] A refused document changes nothing, and going back restores the previous groove
      exactly
- [ ] The other scene and the scene chain are unchanged by a load
- [ ] A document at the work limit does not stop the engine from rendering afterwards
- [ ] The committed WebAssembly engine contains the loader

## Validation

| Token | Command |
|---|---|
| `format` | `pre-commit run --all-files` |
| `unit` | `cmake --build build --config Release --parallel && ctest --test-dir build --build-config Release --output-on-failure` |
| `engine-isolation` | `cmake -S . -B build-engine -DCMAKE_BUILD_TYPE=Release -DPOLY_ENGINE_ONLY=ON && cmake --build build-engine --parallel && ctest --test-dir build-engine --output-on-failure` |
| `webui-e2e` | `npm --prefix webui test` |
| `doc-discipline` | `bash scripts/check-doc-discipline.sh` |
| `wasm-freshness` | `bash scripts/check-wasm-freshness.sh` with the deployed site's URL; cannot pass before deploy (see `M002-decisions.md`) |

## Names used throughout

- `kMaxSpecBytes`, in `engine/include/poly/groove_spec.h`: 65536
- The entry points, as the design's table gives them, in `engine/include/poly/wasm_api.h`
- `tests/wasm_api_spec_tests.cpp`, suite `WasmSpec`
- `webui/tests/spec-engine.spec.mjs`
- In `webui/wasm-host.js`: `loadSpec(bytes, fileName)` and `undoSpec()`, reached by the actions
  `loadSpec` `{bytes, name}` and `undoSpec` `{}`; the window event `polySpecResult`

## Task 1 — The loader refuses a document that is too large

**Files:** modify `engine/include/poly/groove_spec.h`, `engine/src/groove_spec.cpp`,
`tests/groove_spec_tests.cpp`, `docs/groove-spec-parameters.md`.

1. Test `RefusesADocumentThatIsTooLarge`: a valid document padded with spaces to exactly
   `kMaxSpecBytes` loads; one more space gives a single refusal of kind `too-large`, whose
   reason contains `64 KB`, with no pointer, line or lane. See it fail.
2. Declare `kMaxSpecBytes` and return that refusal before the text is read.
3. Say so in the limits table of `docs/groove-spec-parameters.md`.
4. Run the slice's native tokens. Commit.

## Task 2 — The engine loads, refuses and goes back

**Files:** create `tests/wasm_api_spec_tests.cpp`; modify `tests/CMakeLists.txt`,
`engine/include/poly/wasm_api.h`, `engine/src/wasm_api.cpp`, `CMakeLists.txt`.

1. Tests, each comparing whole scenes by their saved bytes and by rendered notes:
   - `LoadsAGrooveWithItsNamesAndNotices`
   - `GoesBackToAnEditedGroove`: a preset, then edits to every kind of field, then a load, an
     edit and going back; a second attempt to go back returns 0.
   - `GoesBackInTheSceneItLoaded`: load into A, select B, go back; A is restored, B is as it was.
   - `LoadingTouchesOneScene`: into A and into B; the other scene and the chain are unchanged.
   - `EachRefusalKindChangesNothing`: one document of every kind, `too-large` included; the
     earlier way back still works afterwards.
   - `RefusesWhileMorphIsSelected`
   - `APresetInThatSceneEndsTheWayBack`, and one in the other scene does not.
   - `ALoadEndsALaneImportsWayBack`
   - `CopiesOneScene`: `poly_copy_scene` leaves the other scene, the selection and the chain.
2. See them fail, implement, see them pass.
3. Add the entry points to `POLY_EXPORTED_FUNCTIONS`.
4. Run the slice's native tokens. Commit.

## Task 3 — The page and the committed engine carry it

**Files:** create `webui/tests/spec-engine.spec.mjs`; modify `webui/wasm-host.js`,
`webui/poly_engine.js`, `webui/poly_engine.wasm`.

1. Browser tests against the committed files:
   - a document just over the work limit, then one just under it, then a preset renders the same
     notes as in a fresh page;
   - a document of exactly `kMaxSpecBytes` made of the worst text is refused in words, and the
     engine still renders;
   - a load while playing reaches the playing engine, with the chain on the other scene too;
   - going back restores a renamed lane, the roles and the preset label;
   - a refused document leaves the state and the playing notes as they were.
2. See them fail against the committed engine, which has no such entry points.
3. Implement `loadSpec` and `undoSpec`. Rebuild with `bash scripts/build-wasm.sh`, copy both
   files into `webui/`, and stage them by path.
4. Measure peak memory for the work-limit and largest-file documents in the real module, with
   both of the page's engines alive, and put the numbers in the evidence.
5. Run every token of the slice. Close the rows and the slice. Commit.
