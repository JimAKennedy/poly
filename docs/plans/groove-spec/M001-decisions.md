# M001 — decisions

Append-only. Every question asked while planning and executing M001, its answer, and
every choice made on the owner's behalf.

## 2026-12-23 — planning M001/S01

- **Decision:** classified as bounded, with no design document — **Why:** one branch of one
  function changes, and a trial fix already showed what it does to every preset.
- **Decision:** the committed `webui/poly_engine.wasm` is not rebuilt in this milestone —
  **Why:** the deployed site builds its own engine; M002/S01 commits the rebuilt one with
  the loader's exports. Until then a local preview keeps the old complement.

## 2026-12-23 — planning M001/S02

- **Q:** Which pulse lengths should Poly accept in a spec? — **A:** 1/1, 1/2, 1/4, 1/8 and
  1/16. Everything else is refused with a message naming the lane and its pulse.
- **Decision:** the declaration is groove-spec's own JSON form, in one string — **Why:** it
  keeps groove-spec's types out of Poly's public headers.
- **Decision:** groove-spec's licence goes inside the plug-in bundle, under `Resources` —
  **Why:** the zip, the macOS package and the Windows installer all ship the bundle, so one
  file covers all three.
- **Decision:** a draft pull request is opened during S02 — **Why:** CI runs only on pull
  requests, and S02 and S04 owe proof on every platform. M008/S01 did the same.

## 2026-12-23 — planning M001/S03

- **Q:** Which sounds should a loaded spec's lanes get? — **A:** Every drum name Poly already
  uses, ignoring case; unknown names get unused notes in a fixed order. This widens the
  requirement *Lane sounds*, which is updated to match.
- **Q:** How strongly should accented hits stand out? — **A:** Normal hits at velocity 80,
  accented hits at about 108.
- **Q:** Is the design in `M001-S03-design.md` approved? — **A:** Yes, including names cut to
  15 characters with `~2` where two would match, and a spec with no lanes loading as one
  lane, switched off.
- **Decision:** names are compared with hyphens and underscores ignored too — **Why:**
  `hi-hat`, `hi_hat` and `HiHat` are one name to a person.
- **Decision:** when two lanes claim one note, the first written keeps it and the other is
  treated as unknown — **Why:** the requirement is that no two lanes share a note.

## 2026-12-23 — planning M001/S04

- **Decision:** the test reads the cases from the fetched groove-spec source — **Why:** a copy
  could fall behind the pin.

## 2026-12-23 — executing M001/S02

- **Decision:** Poly's stated CMake minimum goes from 3.14 to 3.16 — **Why:** groove-spec
  requires 3.16, so 3.14 would no longer configure.

## 2026-12-23 — executing M001/S04

- **Decision:** the four documents in groove-spec's README are rendered too, in their own
  test — **Why:** groove-spec counts them as cases, but they are not files, so the agreed 33
  and 4 leave them out.
- **Decision:** the altered hit, accent and pulse are permanent tests, not one-off checks —
  **Why:** the comparison then stays proven able to fail.
