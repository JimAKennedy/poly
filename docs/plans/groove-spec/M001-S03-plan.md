# M001/S03 — A spec becomes a groove, or a list of refusals

**Slice:** M001/S03 in `docs/plans/groove-spec/ledger.md`
**Rows:** PS07, PS08, PS09, PS10, PS11, PS12, PS13, PS14
**Requirements:** `groove-spec-performance` in `openspec/changes/play-groove-specs/`:
*Refusal instead of approximation*; *Periods are reduced before a lane is filled*; *Nothing
else changes a hit*; *Lane sounds*; *Long lane names*; *A spec with no lanes*; *Untrusted
documents are bounded*; *Loading stays off the audio thread*
**Classification:** architectural; the approved design is `M001-S03-design.md`

## Task status

- [x] 1. A document becomes a groove or its refusals
- [x] 2. Lanes get their sounds
- [x] 3. Names fit, and say when they were shortened
- [x] 4. The empty spec and the evaluator's limits
- [ ] 5. The real-time safety check knows the loader

## Definition of Done

Copied verbatim from the slice:

- [ ] One function takes a document and returns a complete groove with lane names and
      notices, or every refusal
- [ ] A groove loaded over a busy one equals the same groove loaded over an empty one
- [ ] A refused document returns no groove
- [ ] Nothing on the audio thread can reach the loader

## Validation

| Token | Command |
|---|---|
| `format` | `pre-commit run --all-files` |
| `unit` | `cmake --build build --config Release --parallel && ctest --test-dir build --build-config Release --output-on-failure` |
| `engine-isolation` | `cmake -S . -B build-engine -DCMAKE_BUILD_TYPE=Release -DPOLY_ENGINE_ONLY=ON && cmake --build build-engine --parallel && ctest --test-dir build-engine --output-on-failure` |
| `rt-safety` | `bash scripts/check-realtime-safety.sh` |
| `doc-discipline` | `bash scripts/check-doc-discipline.sh` |

## Names used throughout

- `SpecRefusal`, `LoadedSpec` and `loadGrooveSpec` as the design gives them, in
  `engine/include/poly/groove_spec.h`
- `grooveSpecCapabilities()` from S02
- `tests/groove_spec_tests.cpp`, suite `GrooveSpec`

## Task 1 — A document becomes a groove or its refusals

**Files:** modify `engine/include/poly/groove_spec.h`, `engine/src/groove_spec.cpp`,
`tests/groove_spec_tests.cpp`, `docs/groove-spec-parameters.md`.

1. Add tests:
   - `RefusesAPulsePolyDoesNotHave`: a lane at 1/12; one refusal, naming the lane, whose
     reason contains `1/12`.
   - `RefusesAPeriodBeyondSixtyFour`: the union of residues 7 and 11; the reason contains the
     lane, 77 and 64.
   - `ReportsEveryMissingCapability`: two lanes at 1/12 give two refusals, in order.
   - `LocatesTextThatIsNotJson`: `{` gives line 1, column 2 and no pointer.
   - `LocatesAnInvalidPattern`: `euclid [9, 8]` gives the pattern's pointer and a line.
   - `FillsALaneFromItsReducedPeriod`: hits 0 and 40 of 80 give 40 steps with step 0 on.
   - `KeepsPulseOrderAndAccents`: lanes `snare` 1/8 then `kick` 1/16 with an accent keep that
     order, subdivisions 8 and 16, and an accent on exactly the accented steps.
   - `NothingVariesAHit`: with seeds 1, 2 and 3 and every macro at 1, 64 cycles render every
     unaccented hit at one velocity, every accented hit at one higher velocity, and every
     onset exactly on the grid.
   - `LoadsTheSameWhateverCameBefore`: assigning the result over a groove with envelopes,
     humanize, swing and a changed lane 7 gives the same serialised state as assigning it over
     a new one.
2. They do not compile. Declare the types and the function, returning no refusals and an
   empty groove; now they fail on their assertions.
3. Implement steps 1 to 3 of the design. Base velocity 80, `emphasisProb` 0,
   `velocitySpread` 0, `hitCount` the number of hits.
4. Run every token. Commit. Closes PS07, PS08, PS09.

## Task 2 — Lanes get their sounds

**Files:** modify `engine/src/groove_spec.cpp`, `tests/groove_spec_tests.cpp`,
`docs/midi-note-mapping.md`,
`openspec/changes/play-groove-specs/specs/groove-spec-performance/spec.md`.

1. Add tests:
   - `KnownNamesGetTheirNote`: `kick` 36, `snare` 38, `hat` 42, `Hi-Hat` 42, `clave` 75,
     `cowbell` 56; and for each label, `noteLabel(note)` is that label.
   - `UnknownNamesGetUnusedNotes`: `kick`, `b1`, `b2` give 36, 38, 42.
   - `KnownNamesKeepTheirNoteWhateverTheOrder`: `b1` then `kick` give 38 and 36.
   - `NoTwoLanesShareANote`: `hat`, `hihat` and six unknown names give eight notes.
2. Give each label one note: kick 36, rim 37, snare 38, clap 39, hat 42, tom 45, openhat 46,
   cymbal 49, cowbell 56, bongo 60, conga 63, timbale 65, agogo 67, shaker 70, guiro 73,
   clave 75, woodblock 76, cuica 78, triangle 81. Match a lane's name against `noteLabel` and
   `laneName` of each, ignoring case, spaces, `-` and `_`. Known names are placed first in
   written order; the rest take the first free of 36, 38, 42, 45, 46, 39, 43, 50.
3. Document the rule in `docs/midi-note-mapping.md`. Update the requirement *Lane sounds* to
   match, and run `openspec validate play-groove-specs --strict`.
4. Run every token. Commit. Closes PS10.

## Task 3 — Names fit, and say when they were shortened

**Files:** modify `engine/src/groove_spec.cpp`, `tests/groove_spec_tests.cpp`.

1. Add tests: `ShortensALongName` (20 characters become 15, with one notice holding both
   names); `KeepsShortenedNamesApart` (two names sharing 15 characters become two names of at
   most 15, the second ending `~2`); `ShortNamesAreUntouched` (15 characters, no notice).
2. Implement. A shortened name must differ from every other lane's final name.
3. Run every token. Commit. Closes PS11.

## Task 4 — The empty spec and the evaluator's limits

**Files:** modify `engine/src/groove_spec.cpp`, `tests/groove_spec_tests.cpp`.

1. Add tests: `NoLanesLoadsAsSilence` (groove-spec's `readme-1` document gives one lane,
   `active` false, and renders nothing over 16 quarter notes); `ReportsAPeriodTooLong`
   (`euclid [1, 70000]`); `ReportsTooMuchWork` (600 chained names over 65,536 pulses). The
   last two check the refusal's kind and that its reason is not empty.
2. Implement the no-lanes case. The limits need no code, so see those two tests red by passing
   the library an unlimited `Limits`, then restore.
3. Run every token. Commit. Closes PS12, PS13.

## Task 5 — The real-time safety check knows the loader

**Files:** modify `scripts/check-realtime-safety.sh`.

1. Plant `loadGrooveSpec("");` in `Engine::renderRange` and run the check: it passes, which
   is the defect.
2. Add `\bloadGrooveSpec\b` and `\bgroovespec\b` to `PATTERNS`. The check now fails on the
   planted line. Remove it, and the check passes.
3. Run every token. Tick the definition of done, set the slice `done`, commit. Closes PS14.
