---
class: gated
---

# M001/S03 — design: a spec becomes a groove, or a list of refusals

**Slice:** M001/S03 in `docs/plans/groove-spec/ledger.md`
**Requirements:** `openspec/changes/play-groove-specs/specs/groove-spec-performance/spec.md`,
all but *Exact performance* (S04) and *Declared capabilities* (S02)

## Shape

One function in `poly_engine`, called by the web preview (M002) and the plugin (M003):

```cpp
// engine/include/poly/groove_spec.h — allocates; never call from the audio thread.
struct SpecRefusal {
    std::string kind;     // groove-spec's kind, e.g. "missing-capability"
    std::string reason;   // a sentence for a person
    std::string lane;     // empty when the refusal names none
    std::string pointer;  // RFC 6901; meaningful only when hasPointer
    bool hasPointer;
    int64_t line, column; // 1-based; 0 when the refusal has no place
};
struct LoadedSpec {
    GrooveState groove;
    std::array<std::string, kMaxLanes> laneNames; // empty past the last lane
    std::vector<std::string> notices;             // e.g. a shortened name
};
std::variant<LoadedSpec, std::vector<SpecRefusal>> loadGrooveSpec(std::string_view document);
```

The header names no groove-spec type, so callers need neither the library's headers nor
its version. Poly's declaration, from S02, is groove-spec's own JSON form behind
`std::string_view grooveSpecCapabilities()`.

## How it works

1. `groovespec::perform` runs with Poly's declaration and the library's default limits. A
   refusal is copied across and nothing else happens.
2. A new `GrooveState` is filled, starting from its defaults and never from the current
   groove. `emphasisProb` and `velocitySpread` go to 0; they are the only two defaults
   that vary a timeline lane.
3. Each lane is reduced with `groovespec::reduce`, then becomes a timeline lane:
   `fixedPattern` and `fixedPatternLength` from the hits, `cycle` from the reduced period
   and the pulse, `accents` 1.0 on accented steps. `hitCount` is set to match, for the
   editor's display only.
4. Notes, names and notices are assigned in the order the lanes are written.
5. No lanes gives one lane with `active` false.

The function changes nothing it is given, so a refusal cannot leave a half-loaded groove.

## Why not

- **In the plugin layer:** the WebAssembly build has only the engine, so the preview would
  need a second loader that could disagree.
- **A separate library beside the engine:** `wasm_api.cpp` is inside `poly_engine` and has
  to call it, which would make the two depend on each other.
- **Clearing the current groove instead of building a new one:** any setting added to
  `LaneConfig` later would leak through until someone remembered it.

## Names and notes

- A name over 15 characters keeps its first 15. If that repeats another lane's name, the
  last characters become `~2`, `~3` and so on. Each shortened name adds a notice.
- Lane sounds and the base velocity follow the owner's answers in `M001-decisions.md`.

## Real-time safety

`scripts/check-realtime-safety.sh` gains `loadGrooveSpec` and `groovespec` as forbidden
patterns in the files it already scans.
