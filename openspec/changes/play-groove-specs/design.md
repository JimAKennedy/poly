# Design

## Context

Read from Poly's `main` at `90c6b19` and groove-spec `v1.0.0`. The measurements and the
traps in the code are in `docs/plans/groove-spec/vision.md`.

## Goals / Non-Goals

**Goals:** one loader that the preview and the plugin share, so they cannot disagree.

**Non-Goals:** those the vision lists as out of scope.

## Decisions

- **The loader is part of the engine library.** The WebAssembly build contains only the
  engine, so a loader in the plugin would have to be written twice. groove-spec needs no
  VST3 SDK, so engine isolation holds.
- **The library is fetched at a pinned commit**, as the VST3 SDK is, and not vendored.
- **Loading builds a new groove from known-neutral settings** and swaps it in when it is
  complete. Clearing the current groove would miss any setting added later.
- **Conformance is judged from rendered notes**, not from the loader's result, so a fault
  in the engine or the conversion is caught.
- **No new state version.** Every field a loaded groove uses is already saved.

These six follow the vision's proposals. The owner confirmed each when the milestone that needs
it was planned; the answers are in `M001-decisions.md` and `M002-decisions.md` under
`docs/plans/groove-spec/`:

- Lane sounds: any of Poly's own drum names by name, the rest unused notes in a fixed order.
- A loaded spec becomes an ordinary groove; its formulas are not kept.
- Loading replaces the active scene only, with one step back.
- Declared pulses are 1/1, 1/2, 1/4, 1/8 and 1/16.
- Names over 15 characters are shortened, and the load says so.
- A spec with no lanes loads as one lane, switched off.

## Risks / Trade-offs

- **Saved projects can change.** The complement fix alters a project whose source lane's
  fixed pattern differs from its Euclidean settings. The changelog says so.
- **Fixed WebAssembly memory.** The engine has 16 MB and cannot grow. A document at the
  library's work limit may not fit, so this is measured before the preview loads files.
- **Committed WebAssembly artifacts.** Each engine change that ships to the preview has to
  commit a rebuilt `webui/poly_engine.wasm`, and only then.
