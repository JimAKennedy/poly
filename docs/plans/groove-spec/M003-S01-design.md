---
class: gated
---

# M003/S01 design — the plugin loads the same file with the same result

Covers PS24. The page is the one M002 built; this slice gives it a native side.

## What is there today

The editor sends the processor one message per lane for patterns, accents and micro-timing.
Each kind has room for one waiting message, so when several are sent between two audio blocks
only the last arrives. Sending a loaded groove that way would lose most of its lanes. Lane
settings travel separately, as parameter changes, and can land in another block.

## Approaches

1. **One message carries the whole groove, and the audio thread swaps it in at the start of a
   block** (chosen). Nothing can be half applied.
2. Make each kind of message wait in a queue. Lanes would still arrive in different blocks from
   their settings, which the definition of done forbids.
3. Go through `setState()`, as opening a project does. It also replaces the other scene, the
   chain and the note map with the editor's copy, which may be older than the processor's.

## Design

**Loading lives in the controller**, as `loadSpec` and `undoSpec` on `PolyControllerBase`, so host
tests reach it without a web view. It calls the engine's `loadGrooveSpecIntoScene` and
`undoGrooveSpec`, the functions the preview uses. A refusal returns before anything is sent.

**Reaching the audio thread.** `SceneUpdate` carries a scene number and a whole `GrooveState`.
The processor keeps one lock-free slot per scene, of the kind it already uses, so loads into A and
then B cannot displace each other. The scene number means a playing chain cannot send the groove
to the wrong scene. Macros jump to the new groove's values instead of gliding for 0.4 s, or the
first blocks would mix old and new. Opening a project discards an update still waiting from
before it.

**Reaching the host.** The controller sets each parameter's value, then tells the host that values
changed and that the project needs saving. It sends no parameter edits: they would arrive in
later blocks, and would be recorded as automation. Automation already on a lane still wins, as it
does for everything else.

**The page.** `canLoadSpec` becomes true for the plugin, and the `Load` button is no longer hidden
there. The native side answers with a `specResult` message, which `plugin-host.js` turns into the
`polySpecResult` event the page already understands. The file chooser is the operating system's:
the web view opens it on both platforms.

**The preset label** becomes the file's name without its ending, as in the preview.

**Lane names are shared by both scenes in the plugin**, unlike the preview, and presets have the
same limit. Going back restores them unless a preset has changed them since. Giving each scene its
own names would need a new project format, so it is not done here.

## If the preset fault is fixed here

Choosing a preset uses the per-lane messages too. A test of the processor, sending what the editor
sends between two blocks, left 22 of the 62 fixed-pattern lanes wrong, in 16 of the 56 presets.
The fix is to send `SceneUpdate` as well, about ten lines, under a row of its own.

## Testing

- **One shared set** in `tests/fixtures/groove-spec-set.json`: the README's groove, *Psappha*, every
  operator, long and drum-named lanes, no lanes, and each kind of refusal. Beside it, a file of
  expected results. A host test loads the set through the plugin and a browser test loads it
  through the preview; both must match that file.
- The host test also compares the notes the plugin renders with the engine's own.
- **No mixed block:** play at extreme macros, load between blocks, and compare every later block
  with an engine that only ever had the new groove. Also with a chain playing, and a load into A
  then B with no block between.
- The bridge contract test covers the new message, including text that needs escaping.
