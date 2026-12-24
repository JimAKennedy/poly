---
class: gated
---

# Poly plays groove specs — vision

Status: current (2026-12-23)

**Input document for `/jk:assess`.** Not a plan: the outcome, the current state
measured rather than assumed, and the decisions an assessment will have to take.
The milestones are a proposal to argue with, and every decision marked *proposed*
is waiting for an answer.

[Groove spec](https://github.com/JimAKennedy/groove-spec) is a language for writing
a rhythm down as a JSON document, independent of any engine. Version 1 is complete
there: a language design, a C++17 library, a schema, and conformance cases that any
engine can be held to. This is that programme's milestone GS2, which it places in
Poly's repository because the work changes Poly. Its next milestone, meter and
arrangement, waits for this one.

## The principle

**Poly plays exactly what the spec says, or says what it cannot play.** It never
plays something close without saying so. A person can write a rhythm by hand, load
the file, and hear that rhythm.

## Who it is for

**First, a person with a spec file.** They wrote it or were given it, and want to
hear it without rebuilding it lane by lane in the editor.

**Second, the language itself.** No engine has played a spec yet. A flaw in version
1 costs less to fix before meter and arrangement are built on it, so anything
awkward found here goes back to groove-spec as an issue, not around it in Poly.

## What is actually there

Read from `main` at `b6cae47`, and from groove-spec's `main` at `b2434c2`.

| Piece | State |
|---|---|
| Reading, checking and evaluating a spec | Done by the groove-spec library. `perform` returns each lane's hits and accents, or the reasons it is refused |
| Linking it | It builds as a CMake subproject, and its Apache-2.0 code may be used in GPLv3 Poly. It has no release tag, so Poly pins a commit |
| Playing an arbitrary pattern | Yes. A lane in timeline mode plays `fixedPattern`, up to 64 steps, and the macros skip it |
| Accents | Yes. `accents` boosts the marked steps the same way every time; `emphasisProb` can add a random boost on top |
| Replacing a whole groove | Yes, for factory presets, through `applyPreset`. Nothing loads one from a file |
| Dropping a file | A `.mid` onto one lane, in the plugin and the web preview, with a revert for that lane |
| Undoing a whole-groove change | No |
| Telling the user why a file was refused | No. A rejected `.mid` is ignored |

**groove-spec's own cases are the test.** It has 163 case files. 28 expect a
performance, and all 28 fit 8 lanes and 64 steps, at a pulse of 1/16. The other
135 expect a refusal.

### What the July finding means now

groove-spec's vision reports that Poly played a complement wrongly: 75 of 120 steps,
when the lane was derived with `kotekanSourceLane` from a lane playing a fixed
pattern. `buildLanePattern` still derives from the source's Euclidean settings.
**It does not block this programme.** The library resolves complements before Poly
sees them, so each lane arrives as a plain list of hits. It remains a defect for
grooves built in the editor, and belongs in an issue of its own.

### Four traps in the code

- **Periods must be reduced.** The capability check uses the shortest repeating
  period, but the performance keeps the period as written. Hits at 0 and 40 of 80
  pass a 64-step limit and arrive with a period of 80. Poly must reduce the hits
  and accents together before filling a lane.
- **Pulses are fewer than the engine suggests.** The engine accepts any subdivision
  from 1 to 16, but the plugin's parameter offers only 1, 2, 4, 8 and 16 and rounds
  anything else to the nearest. A triplet pulse would be changed silently, which is
  exactly what the principle forbids.
- **A new lane is not neutral.** By default `emphasisProb` is 0.5 and
  `velocitySpread` is 0.05. Global envelopes still act on timeline lanes. A loaded
  groove must set everything that can add, drop, move or restress a hit.
- **Lane names are short.** The plugin refuses names over 15 characters. The
  language has no limit.

## What success looks like

- *Psappha*'s opening, loaded from groove-spec's own case file, plays its published
  onsets in Poly.
- Every conformance case Poly's declaration covers renders with the same hits and
  accents, checked in CI from Poly's rendered output and not from the library's
  answer.
- A 77-pulse sieve is refused, and the user reads which lane needs 77 and that Poly
  has 64.
- A refused file leaves the current groove untouched.
- Existing presets and saved projects sound the same as before.

## Proposed milestones

### PS1 — The engine plays a spec

The library is linked and pinned. Poly has a capability declaration. One function
turns a performance into a `GrooveState`, or returns the refusals. It runs when a
file is loaded, never on the audio thread. The conformance cases run against
rendered output.

**Demo:** a test loads the *Psappha* case and finds its onsets in the rendered MIDI.

**Why first.** It needs no interface, and it is where a flaw in the language would
show.

### PS2 — The web preview loads a spec

A person drops or chooses a spec file, hears it, and can put back what was there
before. A refusal is shown in words, with the lane or the place in the file.

**Demo:** drop the README's groove from groove-spec and hear it; drop the 77-pulse
sieve and read why not.

### PS3 — The plugin loads a spec

The same action, the same messages and the same result in the plugin, with the
groove saved in the DAW project like any other.

**Demo:** load a spec in Cubase, save, reopen, and hear the same accented rhythm.

## Sequencing

PS1 blocks both others. PS2 comes before PS3 because the preview is quicker to
change while the interaction is being settled. **groove-spec's next milestone could
resume after PS1**, since that is where the language meets an engine; groove-spec's
ledger currently waits for Poly to perform version 1 specs, and should name PS1 or
PS3.

## Out of scope

- **Writing a spec from a groove.** Export needs its own decisions, because Poly's
  state holds much that the language does not describe.
- **Meter, accent levels and arrangements.** They are version 2 of the language.
- **Editing a spec's formulas in Poly.**
- **Fixing the `kotekanSourceLane` complement.**
- **Raising the 8-lane or 64-step limits.** The declaration states them.
- **A general guide to adopting groove-spec.** It belongs in groove-spec, written
  from what this programme learns.

## Decisions for assessment

1. **Which sound does each lane get?** A spec names lanes and deliberately says
   nothing about notes. *Proposed:* match common names (`kick`, `snare`, `hat`) to
   the notes in `docs/midi-note-mapping.md`, give the rest unused notes in a fixed
   order, and let the user change them as they can today.
2. **What is a loaded spec afterwards?** *Proposed:* an ordinary editable groove.
   The formulas are not kept in Poly; the file remains the original. Keeping the
   spec's text in the project would preserve them, at the cost of a new state
   version and a rule for when edits make the text untrue.
3. **What does loading replace?** *Proposed:* the active scene only, with one step
   back to what was there. Scene chains and the other scene stay as they are.
4. **Which pulses does Poly declare?** *Proposed:* 1/1, 1/2, 1/4, 1/8 and 1/16,
   which both the engine and the plugin play exactly. Triplets and 1/32 are refused
   at first. Reaching them through `tempoMultiplier` needs its rounding measured.
5. **What happens to a lane name over 15 characters?** *Proposed:* shorten it for
   display and say so, since the name does not change the rhythm.
6. **How does a spec with no lanes load?** It is legal and silent, but the plugin's
   lane count starts at 1. *Proposed:* one lane, switched off.
7. **When does this start?** The open-source-launch ledger still has open
   milestones. *Proposed:* after the first release, unless groove-spec's next
   milestone is wanted sooner.
