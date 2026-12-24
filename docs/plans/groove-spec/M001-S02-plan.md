# M001/S02 — Poly links groove-spec and states what it can play

**Slice:** M001/S02 in `docs/plans/groove-spec/ledger.md`
**Rows:** PS03, PS04, PS05, PS06
**Requirements:** `groove-spec-performance` in `openspec/changes/play-groove-specs/`:
*Declared capabilities*
**Classification:** bounded

## Task status

- [x] 1. The engine links groove-spec at a pinned commit
- [ ] 2. The declaration is one definition, held to the engine and the plugin
- [ ] 3. The parameter table lives in Poly's docs
- [ ] 4. The bundle carries groove-spec's licence, and the package tests look for it
- [ ] 5. CI proves it on every platform

## Definition of Done

Copied verbatim from the slice:

- [ ] Poly's engine builds with groove-spec on macOS, Linux and Windows and for
      WebAssembly, pinned by full commit SHA, in CI
- [ ] Poly's capability declaration is one definition in code, and a test fails if it
      disagrees with the engine's limits or the plugin's subdivision values
- [ ] The table of which Poly parameter performs which concept is in Poly's docs
- [ ] The packages Poly ships carry groove-spec's licence

## Validation

| Token | Command |
|---|---|
| `format` | `pre-commit run --all-files` |
| `unit` | `cmake --build build --config Release --parallel && ctest --test-dir build --build-config Release --output-on-failure` |
| `engine-isolation` | `cmake -S . -B build-engine -DCMAKE_BUILD_TYPE=Release -DPOLY_ENGINE_ONLY=ON && cmake --build build-engine --parallel && ctest --test-dir build-engine --output-on-failure` |
| `guards` | `bash scripts/check-guards.sh` |
| `doc-discipline` | `bash scripts/check-doc-discipline.sh` |

## Names used throughout

- `engine/include/poly/groove_spec.h`, `engine/src/groove_spec.cpp` — created in task 2,
  extended by S03
- `std::string_view poly::grooveSpecCapabilities()` — task 2
- `tests/groove_spec_tests.cpp`, suite `GrooveSpec` — created in task 1, extended by S03
- `docs/groove-spec-parameters.md` — task 3
- `Contents/Resources/licenses/groove-spec-LICENSE.txt` — task 4

## Task 1 — The engine links groove-spec at a pinned commit

**Files:** modify `CMakeLists.txt`, `engine/CMakeLists.txt`, `tests/CMakeLists.txt`; create
`tests/groove_spec_tests.cpp`.

1. Create the test `GrooveSpec.LibraryPerformsTheEmptySpec`: `groovespec::perform` on
   `{"schemaVersion":1,"ensemble":{"lanes":{}},"statements":[]}` gives a performance with no
   lanes. Add the file and `groovespec::groovespec_json` to `poly_tests`. The build fails:
   the target does not exist.
2. In the top-level `CMakeLists.txt`, before `add_subdirectory(engine)`, declare and make
   available `groovespec` from `https://github.com/JimAKennedy/groove-spec.git` at
   `3ed9872b5f49bbe7db969b08963bf6f922fa4f2a`, commented `v1.0.0`. Call
   `jk_suppress_sdk_warnings` on `groovespec` and `groovespec_json`.
3. Link `groovespec::groovespec_json` to `poly_engine` as `PRIVATE`.
4. Build and run the test. Then run `bash scripts/build-wasm.sh`, and check that
   `webui/poly_engine.js` and `webui/poly_engine.wasm` are untouched.
5. Run every token. Commit. PS03 stays open until task 5.

## Task 2 — The declaration is one definition, held to the engine and the plugin

**Files:** create `engine/include/poly/groove_spec.h`, `engine/src/groove_spec.cpp`; modify
`engine/CMakeLists.txt`, `tests/groove_spec_tests.cpp`.

1. Add tests that read `grooveSpecCapabilities()` with `groovespec::readCapabilities`:
   - `DeclaresTheEnginesLimits`: `maxLanes` is `kMaxLanes`, `maxPeriod` is `kMaxSteps`,
     `accent` is true, and the operators are the nine of version 1.
   - `DeclaresOnlyPulsesThePluginKeeps`: each pulse is `1/n`, and `n` survives
     `params::engineToNormCore` then `normToEngineCore` for offset 1 unchanged; and every
     value the parameter can take is declared.
   They do not compile.
2. Add the header, documented as never to be called from the audio thread, and the source,
   returning groove-spec's JSON form with pulses 1/1, 1/2, 1/4, 1/8 and 1/16.
3. See each test red once: change 64 to 65, then add `1/12`. Restore.
4. Run every token. Commit. Closes PS04.

## Task 3 — The parameter table lives in Poly's docs

**Files:** create `docs/groove-spec-parameters.md`; modify `docs/README.md`,
`.github/docs-drift-map.yml`.

1. Bring across §8 of groove-spec's language design at commit
   `dec44962b38c7c42a67920f4418b22356ebbecd1`, crediting it. Lead with what Poly plays from a
   version 1 spec and with the declaration's limits. Drop the milestone letters, which name
   work that was never scheduled. Correct the complement warning: PS01 fixed it.
2. List the page in `docs/README.md`. Map `engine/include/poly/groove_spec.h` and
   `engine/src/groove_spec.cpp` to it in the drift map.
3. Check each parameter the table names exists in `engine/include/poly/types.h`.
4. Run every token. Commit. Closes PS05.

## Task 4 — The bundle carries groove-spec's licence, and the package tests look for it

**Files:** modify `plugin/CMakeLists.txt`, `scripts/packaging/test-macos-pkg.sh`,
`scripts/packaging/test-windows-msi.ps1`.

1. In both package tests, after the check that the bundle was installed, fail unless
   `poly_plugin.vst3/Contents/Resources/licenses/groove-spec-LICENSE.txt` exists there.
2. In `plugin/CMakeLists.txt`, copy groove-spec's `LICENSE` to that name in the build
   directory and add it with `smtg_target_add_plugin_resource(poly_plugin … licenses)`.
3. Build. Check the file is in `build/VST3/Release/poly_plugin.vst3` and equals the source's
   `LICENSE`.
4. Run every token. Commit. PS06 stays open until task 5, since neither package test may run
   on a development machine.

## Task 5 — CI proves it on every platform

**Files:** the evidence file, the ledger, this plan.

1. Push the branch and open a draft pull request into `main`.
2. Wait for CI. Record the run, and the result of the jobs that build on macOS, Linux and
   Windows, `wasm-build`, `engine-isolation`, `package-macos` and `package-windows`.
3. Tick the definition of done, set PS03, PS06 and the slice `done`, run `format` and
   `doc-discipline`, commit.
