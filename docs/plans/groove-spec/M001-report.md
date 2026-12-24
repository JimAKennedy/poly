# M001 — The engine plays a spec

**Review-gate report.** Generated from the ledger, `git log`, the evidence files and
`M001-decisions.md`. `/jk:ship` is the next step, and it is the owner's to take.

**Vision:** A groove spec given to Poly's engine comes out as exactly its hits and accents,
or as the reasons it cannot be played.

**Branch:** `milestone/M001-engine-plays-specs` · **Ledger:** `docs/plans/groove-spec/ledger.md` ·
**Draft PR:** #425

## The result

groove-spec `v1.0.0` has 37 case files that expect a performance. Poly renders 33 of them
exactly, *Psappha* among them, and refuses the other 4 because they use a pulse Poly does not
have. The four documents in groove-spec's README render exactly too. No user can load a
document yet: the web preview is M002 and the plug-in is M003.

## Slices

| Slice | Title | Rows | Status |
|---|---|---|---|
| M001/S01 | Complement lanes follow what the source plays | PS01–PS02 | done |
| M001/S02 | Poly links groove-spec and states what it can play | PS03–PS06 | done |
| M001/S03 | A spec becomes a groove, or a list of refusals | PS07–PS14 | done |
| M001/S04 | The rendered output is proven | PS15–PS16 | done |

## Look at these twice

1. **Some saved projects will sound different.** A complement lane now follows the fixed
   pattern its source plays. That changes a project only where the pattern was edited away
   from the source lane's Hits, Steps and Rotation. Factory presets are unchanged: 153,855
   events compared, none different. The changelog says so.
2. **CMake 3.16 is now the minimum**, up from 3.14, because groove-spec needs it.
3. **The guide's preview keeps the old complement behaviour when run locally**, until M002
   commits a rebuilt WebAssembly engine. The deployed site builds its own.
4. **A draft pull request was opened during the run**, to get proof on every platform. It has
   no auto-merge.

## Found and left alone

- **Other licences may be missing from the packages.** groove-spec's now ships inside the
  bundle. No sign was found that Poly's own licence, or notices for the VST3 SDK and choc,
  ship with it. This belongs to the open-source launch.
- **A timeline lane with a pattern length of 0** is still read by its Euclidean settings when
  another lane is weighted towards it (`timelineSourceLane`). It is the same kind of fault as
  the complement one, in a different feature.

## Definition of done

**M001/S01**

- [x] The complement of the 40-pulse *Psappha* sieve and of a 16-step son clave, each
      played as a fixed pattern, is wrong on no step, by a test seen red on the old code
- [x] Every factory preset renders the same events as before the change, at its shipped
      macros and at both ends of density and complexity
- [x] `docs/engine-spec.md` says which pattern a complement is taken from, and the
      changelog says which saved projects change

**M001/S02**

- [x] Poly's engine builds with groove-spec on macOS, Linux and Windows and for
      WebAssembly, pinned by full commit SHA, in CI
- [x] Poly's capability declaration is one definition in code, and a test fails if it
      disagrees with the engine's limits or the plugin's subdivision values
- [x] The table of which Poly parameter performs which concept is in Poly's docs
- [x] The packages Poly ships carry groove-spec's licence

**M001/S03**

- [x] One function takes a document and returns a complete groove with lane names and
      notices, or every refusal
- [x] A groove loaded over a busy one equals the same groove loaded over an empty one
- [x] A refused document returns no groove
- [x] Nothing on the audio thread can reach the loader

**M001/S04**

- [x] Every groove-spec case that expects a performance either renders with the case's
      hits and accents or is refused for a pulse Poly does not declare; the test counts
      both, 33 and 4 at `v1.0.0`, so a case cannot be skipped unseen
- [x] The test reads rendered notes, and fails when one hit, one accent or one lane's
      pulse is altered
- [x] groove-spec has an issue for anything awkward found, or the evidence says there
      was nothing

## Validation

| Slice | Tokens, all exit 0 | Tests: full build / engine only |
|---|---|---|
| S01 | `format`, `unit`, `engine-isolation`, `rt-safety`, `site-unit`, `doc-conformance`, `doc-discipline` | 742 / 608 |
| S02 | `format`, `unit`, `engine-isolation`, `guards`, `doc-discipline` | 745 / 611 |
| S03 | `format`, `unit`, `engine-isolation`, `rt-safety`, `doc-discipline` | 766 / 632 |
| S04 | `format`, `unit`, `engine-isolation`, `doc-discipline` | 771 / 637 |

S01 also ran 443 site unit tests and 344 doc-conformance tests. CI passed every job on the
last code change: Linux 637 tests, macOS 771, Windows 771, with the WebAssembly build, both
installer tests, pluginval and the site's end-to-end tests.

## Traceability

- docs(groove-spec): plan M001's four slices — M001/S01, M001/S02, M001/S03, M001/S04
- fix(engine): a complement lane follows what its source plays — M001/S01 (PS01)
- test(engine): hold preset complements to sources that agree — M001/S01 (PS02)
- build(engine): link groove-spec at a pinned commit — M001/S02 (PS03)
- feat(engine): declare what Poly can play from a groove-spec document — M001/S02 (PS04)
- docs: say which Poly parameter performs each groove-spec idea — M001/S02 (PS05)
- build(plugin): ship groove-spec's licence inside the bundle — M001/S02 (PS06)
- docs(groove-spec): record CI's proof and close M001/S02 — M001/S02 (PS03, PS06)
- feat(engine): load a groove-spec document as a groove, or say why not — M001/S03 (PS07, PS08, PS09)
- feat(engine): give a spec's lanes their sounds — M001/S03 (PS10)
- feat(engine): fit a spec's lane names, and say when one was cut — M001/S03 (PS11)
- feat(engine): load a spec with no lanes as silence, and report its limits — M001/S03 (PS12, PS13)
- chore(rt-safety): fail when the render path can reach the spec loader — M001/S03 (PS14)
- test(engine): render every groove-spec case and compare the notes — M001/S04 (PS15)
- docs(groove-spec): record CI's proof and close M001/S04 — M001/S04 (PS15, PS16)

Commits with no slice: none. This report's own commit is not listed.

## Decisions

Copied from `M001-decisions.md`.

Append-only. Every question asked while planning and executing M001, its answer, and
every choice made on the owner's behalf.

### 2026-12-23 — planning M001/S01

- **Decision:** classified as bounded, with no design document — **Why:** one branch of one
  function changes, and a trial fix already showed what it does to every preset.
- **Decision:** the committed `webui/poly_engine.wasm` is not rebuilt in this milestone —
  **Why:** the deployed site builds its own engine; M002/S01 commits the rebuilt one with
  the loader's exports. Until then a local preview keeps the old complement.

### 2026-12-23 — planning M001/S02

- **Q:** Which pulse lengths should Poly accept in a spec? — **A:** 1/1, 1/2, 1/4, 1/8 and
  1/16. Everything else is refused with a message naming the lane and its pulse.
- **Decision:** the declaration is groove-spec's own JSON form, in one string — **Why:** it
  keeps groove-spec's types out of Poly's public headers.
- **Decision:** groove-spec's licence goes inside the plug-in bundle, under `Resources` —
  **Why:** the zip, the macOS package and the Windows installer all ship the bundle, so one
  file covers all three.
- **Decision:** a draft pull request is opened during S02 — **Why:** CI runs only on pull
  requests, and S02 and S04 owe proof on every platform. M008/S01 did the same.

### 2026-12-23 — planning M001/S03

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

### 2026-12-23 — planning M001/S04

- **Decision:** the test reads the cases from the fetched groove-spec source — **Why:** a copy
  could fall behind the pin.

### 2026-12-23 — executing M001/S02

- **Decision:** Poly's stated CMake minimum goes from 3.14 to 3.16 — **Why:** groove-spec
  requires 3.16, so 3.14 would no longer configure.

### 2026-12-23 — executing M001/S04

- **Decision:** the four documents in groove-spec's README are rendered too, in their own
  test — **Why:** groove-spec counts them as cases, but they are not files, so the agreed 33
  and 4 leave them out.
- **Decision:** the altered hit, accent and pulse are permanent tests, not one-off checks —
  **Why:** the comparison then stays proven able to fail.
