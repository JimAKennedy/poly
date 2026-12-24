---
class: gated
---

# Poly plays all of groove-spec version 2 — vision

Status: current (2026-12-24)

**Input document for `/jk:assess`.** Not a plan: the outcome, the current state measured
rather than assumed, and the decisions an assessment will have to take. The milestones are a
proposal to argue with, and every decision marked *proposed* is waiting for an answer.

Poly loads [groove-spec](https://github.com/JimAKennedy/groove-spec) documents in the plugin
and in the browser. It reads version 2 of the language and refuses two of its features:
**accents of more than one strength**, and **arrangements**, which play named passages in order
for stated lengths. This is the work that ends both refusals.

## The principle

It does not change. **Poly plays exactly what the spec says, or says what it cannot play.**
Version 2 adds two ways to break it: a minor accent that sounds like a major one, and a passage
that starts in the wrong place.

## Who it is for

**First, a person writing a piece and not a loop.** They can now write eight bars of one groove,
twelve of another and four of the first again. Today they must split that into files and rebuild
the order by hand.

**Second, a person whose rhythm has more than one strength of beat**: a strong beat 1 and a
lighter beat 3, or the grouped beats of a 7/8.

**Third, the language itself.** groove-spec's next milestone, where a groove changes over time,
says in its ledger that it starts when Poly performs version 2. A flaw in passages costs less to
fix before that is built on them. Anything awkward found here goes back to groove-spec as an issue.

## What is actually there

Read from `main` at `9c1d29f`, and from groove-spec `v2.1.0`, which Poly pins.

| Piece | State |
|---|---|
| Reading version 2, meters included | Done. A meter moves no hit; an accent may name one of its levels |
| The hits, accent levels and passages of a document | Done by the library, which gives each hit its level, each passage as a loop, and each entry's start and length as exact fractions |
| Accents of different strengths in the engine | **Already possible.** Each step holds an accent from 0 to 1, and the boost is proportional. The loader writes only 0 or 1 |
| Editing an accent | On or off. A click on a graded accent would turn it off, and the next would set it to full |
| Playing grooves in order | Partly. The scene chain orders scenes A and B; see below |
| Loading, refusals and `Go back` | Done, the same in both places, for one scene |
| Saving with the project | Done for scenes and the chain. There is nowhere to save a third groove |

### What each feature opens

groove-spec has 123 cases that expect a performance.

| Cases | Count |
|---|---|
| Poly plays today | 65 |
| Need only more accent levels | 19 |
| Need arrangements (one of them needs levels too) | 26 |
| Need a pulse Poly lacks, and stay refused | 13 |

A few of the 26 last for billions of bars. A limit on length, if there is one, would refuse those.

### Accent levels are nearly free

A plain hit from a spec plays at velocity 80 and an accented one at 108. These are the
velocities the engine's formula gives when levels are spread evenly between them:

| Levels | Velocities, strongest first |
|---|---|
| 1 | 108 |
| 2 | 108, 94 |
| 3 | 108, 99, 89 |
| 4 | 108, 101, 94, 87 |

No engine change is needed. No accent list in groove-spec's cases is longer than three.

### The scene chain is not an arrangement

It looks like one, and it cannot carry one exactly. This was read from the code, not tested.

| | An arrangement | The scene chain |
|---|---|---|
| Different grooves | Any number of passages | Two, A and B |
| Length of an entry | Any whole number of the passage's pulses, or bars of its own meter | 1 to 32 bars of the DAW's meter |
| Where a pattern begins | At its first pulse, each time its entry starts | Wherever the song position puts it |
| Where changes happen | At the entry's exact time | At the start of the next audio block after a bar line |
| Where it starts | One fixed place | The bar where playback was started |

**The third row matters most.** Poly works out each step from the song's position, which is what
makes playback repeatable. A 7/8 passage entered at bar 9 of a 4/4 song would start in the middle
of its pattern. An arrangement needs each entry to count from its own start.

**The last row matters in a DAW.** Press play at bar 20 and the chain begins its first entry
there. An arrangement must give bar 20 the same notes however the song got there.

Fifteen of the 26 cases have no more than two passages and only entries of 1 to 32 whole 4/4 bars.
That is the most the chain's form could hold, before asking whether their patterns start in the
right place.

### Traps

- **The declaration cannot state every limit.** groove-spec lets an engine say yes or no to
  arrangements, and nothing about how many passages or entries it holds. Poly must refuse those
  itself, as it does files over 64 KB. Tell groove-spec.
- **A period check covers a passage no entry uses.** The language checks every passage, so an
  unused one can still have a file refused.
- **A lane is one lane throughout.** It keeps its sound and name in every passage, and is silent
  where a passage does not play it. The 8-lane limit counts all of them.
- **Entries need not fall on the DAW's bars.** A 7/8 passage in a 4/4 project moves every later
  entry off them. That is what the file says.
- **A note can still be sounding when its passage ends.**
- **Grooves reach the audio thread whole.** One is 18,768 bytes, and none of this may allocate
  there.
- **The browser's own renderer has a second copy of the chain logic**, which assumes 4/4 bars.
  An arrangement must not be worked out twice.

## What success looks like

- Every groove-spec case that needs levels or an arrangement renders with the right hits, at the
  right times, with the right accents, or is refused for a limit Poly states. It is checked in CI
  from Poly's rendered output, as today's 65 are.
- Of two accents in a lane, the stronger is always louder.
- groove-spec's README arrangement (A for 8 bars, B for 12, A for 4) plays in Cubase, and again
  after saving and reopening.
- Starting playback in the middle of an arrangement gives the notes that playing up to that point
  would have given.
- Any sequence of audio block sizes gives the same notes.
- A person can see which passage is playing.
- Every preset, saved project and one-loop spec sounds as it did.

## Proposed milestones

### GV1 — Accents have levels

Poly declares the levels it plays, the loader sets their strengths, and the editor shows them
without losing them. It covers the engine, the browser and the plugin, because the way in exists.

**Demo:** load the README's hat with a major accent on beat 1 and a minor one on beat 3, and hear
the difference in the plugin.

**Why first.** It is small, it needs no new saved state, and 19 cases open.

### GV2 — The engine plays an arrangement

Passages and entries, with each entry counting from its own start. The conformance cases run
against rendered output, in random block sizes and from random starting points. There is no
interface yet.

**Demo:** a test renders the README's three entries and finds the hits at pulses 0, 128 and 320.

**Why its own milestone.** This is the hard part, and where a flaw in the language would show.

### GV3 — A person loads and follows a piece

Loading, refusing and going back in the browser and the plugin; seeing the passages and which one
is playing; saving with the project, and a Cubase test of it.

**Demo:** load the README's arrangement in Cubase, watch it move from A to B, save, reopen, and
hear the same piece.

## Sequencing

GV1 depends on nothing here. GV3 depends on GV2. GV2 does not need GV1, but one arrangement case
uses both. **groove-spec's next milestone waits for all of version 2**, and its ledger says so.

## Out of scope

- **Version 3 of groove-spec**, in which grooves change over time. It is not released.
- **Triplets and other new pulses.** Those 13 cases stay refused.
- **Raising the 8-lane or 64-step limits.**
- **Writing a spec from a groove**, or writing an arrangement in Poly.
- **Replacing the scene chain.** It does what its users expect, and saved projects use it.
- **Showing the meter, or following it.** It changes no hit.

## Decisions for assessment

1. **How loud is each level?** *Proposed:* spread evenly from 108 down, as in the table, by the
   longest accent list in the document. Level 2 then sounds the same in every lane of one file.
   Judge this by ear before it is fixed.
2. **How many levels does Poly declare?** *Proposed:* four. The steps are then 7 velocities apart,
   and smaller ones may not be heard.
3. **What does clicking an accent do?** *Proposed:* step through the strengths and then off, with
   the strength visible. Leaving it as it is would lose a level on any double click.
4. **How does the engine carry an arrangement?** *Proposed:* as a thing of its own beside scenes A
   and B, with its own passages and its own clock. Stretching the chain would change what saved
   projects play. The design settles the mechanism.
5. **What does loading one replace?** *Proposed:* neither scene. The arrangement becomes a further
   choice beside A, B and Morph, and `Go back` removes it or restores the last one.
6. **Where does it start?** *Proposed:* at the start of the song, bar 1. Starting it at a chosen
   bar is useful in a DAW, and may be worth having at once.
7. **What happens at its end?** The language leaves this to the engine. *Proposed:* it stops, as
   the README says ("and then it is over"), with a switch to repeat it.
8. **What can a person edit?** *Proposed:* the lanes of any passage, as in a scene. The order and
   the lengths are shown and not edited, because the file remains the original.
9. **What are the limits?** *Proposed:* 8 passages and 64 entries, with a stated greatest length.
   Eight grooves are about 150 KB of saved state. No case has more than 3 passages or 4 entries,
   so real pieces should set these numbers.
10. **When does this start?** open-source-launch M011 was to resume next. *Proposed:* GV1 and GV2
    first if groove-spec is to move on; otherwise M011 first.
