---
class: gated
---

# M002/S01 design — the WebAssembly engine loads a spec and can go back

Covers PS17 to PS20. The requirements are in
`openspec/changes/play-groove-specs/specs/groove-spec-loading/spec.md` and are not repeated
here.

## What was measured

In a 16 MB WebAssembly heap that cannot grow, built with the project's own Emscripten:

| Document | Result |
|---|---|
| Just under and just over groove-spec's work limit, every pulse sounding | about 3 MB; the engine carries on |
| 64 KB of the worst text found (a list of zeros) | about 8 MB; the engine carries on |
| 128 KB of the same text | the engine aborts and never plays again |

So the work limit already protects the engine, and the size of the file does not. The largest
groove among groove-spec's own cases that is a piece of music is about 5 KB.

## Approaches

1. **The engine holds the way back** (chosen). It keeps a copy of the scene a load replaces, as
   it already does for one lane of a `.mid`.
2. The page reads every field out and writes them back. A field added later would be missed,
   which is the fault "restored exactly" rules out.
3. The page keeps a second engine as the backup. It needs no new engine state, but a second
   copy of every rule about when the way back expires.

## Design

**A size limit in the loader.** `loadGrooveSpec` refuses a document over 64 KB before reading
it, with kind `too-large` and a sentence giving the limit. It belongs there so that the plugin
gives the same answer in M003.

**New entry points**, declared in `wasm_api.h` and exported in `CMakeLists.txt`:

| Entry point | Does |
|---|---|
| `poly_load_spec(ctx, data, size)` | Replaces the selected scene and returns 1, or changes nothing and returns 0 |
| `poly_spec_max_bytes()` | The size limit, so the page never copies a huge file into the heap |
| `poly_spec_lane_name(ctx, lane)` | A lane's name after a load |
| `poly_spec_notice_count`, `poly_spec_notice` | Changes made to fit |
| `poly_spec_refusal_count`, and `_kind`, `_reason`, `_lane`, `_line`, `_column` | Every refusal |
| `poly_spec_undo_scene(ctx)` | The scene that can be put back, 0 or 1, or -1 |
| `poly_undo_spec(ctx)` | Puts that scene back, whichever scene is selected now |
| `poly_copy_scene(dst, src, scene)` | Copies one scene and nothing else |

**When Morph is selected** there is no single scene to replace, so the load is refused in words
like any other refusal.

**The way back** holds one groove. The next successful load replaces it; a preset applied to
that scene drops it; a refused document leaves it alone. A load also drops the per-lane `.mid`
way back, which would otherwise put an old lane into the new groove.

**The playing copy.** The page runs two engines, one it edits and one it plays. The edited one
loads or goes back, then `poly_copy_scene` hands that scene to the playing one. The chain may
have the playing one on the other scene, so the scene is always named.

**Lane names** live in the page, not the engine, so `wasm-host.js` keeps the names, roles and
preset label beside the engine's copy. S01 adds that part, because "restored exactly" includes
the names. S02 adds what a person sees.

## Testing

Native tests cover the loader's limit, every refusal kind, each scene, the chain, and a
comparison of whole grooves. Browser tests run the committed WebAssembly: the work limit, the
largest file allowed, and names coming back.
