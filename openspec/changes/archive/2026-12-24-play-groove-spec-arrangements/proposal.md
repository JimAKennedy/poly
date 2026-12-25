# Proposal

## Why

Poly reads version 2 of [groove-spec](https://github.com/JimAKennedy/groove-spec) and
refuses two of its features: accents of more than one strength, and arrangements, which
play named passages in order for stated lengths. A person can write a whole piece as a
spec and cannot hear it. groove-spec's next milestone also waits for an engine that
performs all of version 2. The full case is in `docs/plans/groove-spec-v2/vision.md`.

## What Changes

- Poly plays up to four accent levels, each a different loudness, and the editor shows
  and sets them. A spec with one level stands out more than it did.
- Poly plays an arrangement exactly, counting each entry from its own start, beside the
  two scenes and the scene chain and without changing either.
- A person loads a piece in the web preview and the plugin, sees its passages and which
  one is playing, and copies a passage to a scene to edit it.
- A piece is saved with the project and can be exported as MIDI.

## Capabilities

### New Capabilities
- `groove-spec-arrangements`: how Poly plays, shows, saves and exports an arrangement.

### Modified Capabilities
- `groove-spec-performance`: more accent levels and arrangements are declared, and are no
  longer refused.
- `groove-spec-loading`: loading a piece replaces the piece and not a scene.

Both come from the change `play-groove-specs`, which has to be archived before this one.

## Impact

- **Engine:** the loader, a new piece beside `SceneState`, and rendering it.
- **Saved state:** a new state version, for the piece and how it is played.
- **Plugin:** a new parameter that chooses the scenes or the piece. The scene selector
  keeps its three values, so saved automation is unchanged.
- **Interface:** the shared WebUI, its hosts, and the bridge schema.
- **Dependency:** none new.
