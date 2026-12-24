# Proposal

## Why

[Groove spec](https://github.com/JimAKennedy/groove-spec) `v1.0.0` writes a rhythm
down as a JSON document that any engine can perform, and no engine performs it yet.
A person with a spec file has to rebuild it in Poly lane by lane. A flaw in the
language also costs less to fix before meter and arrangement are built on it.
The full case is in `docs/plans/groove-spec/vision.md`.

## What Changes

- Poly links the groove-spec library, pinned to the commit `v1.0.0` names, and
  declares what it can perform.
- A spec document becomes a groove that plays exactly its hits and accents, or a list
  of reasons it cannot.
- The web preview and the plugin load a spec file, show refusals in words, and can put
  the previous groove back.
- A complement lane (`kotekanSourceLane`) follows what its source lane plays. Today it
  follows the source's Euclidean settings even when the source plays a fixed pattern.
  A saved project where the two differ will sound different, and correct.

## Capabilities

### New Capabilities
- `groove-spec-performance`: what Poly plays when given a spec, and what it refuses.
- `groove-spec-loading`: how a person loads a spec in the web preview and the plugin.
- `complement-lanes`: what a lane derived from another lane plays.

### Modified Capabilities

None.

## Impact

- **Dependency:** groove-spec, C++17, Apache-2.0, with no dependencies of its own. It
  is built on every platform Poly ships to and for WebAssembly.
- **Engine:** `engine/src/engine.cpp` for complement lanes; a new loader that is never
  called from the audio thread; new exports in `engine/src/wasm_api.cpp`.
- **Interface:** the shared WebUI, its hosts, and the bridge schema.
- **Saved state:** no new state version. A loaded spec becomes an ordinary groove.
