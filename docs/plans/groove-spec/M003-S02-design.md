---
class: gated
---

# M003/S02 design — Cubase keeps it, and the guide explains it

Covers PS25 and PS26.

## Surviving a saved project

Every field a loaded groove uses is already saved, so no new state version is expected. A host
test loads a spec, saves, restores into a fresh plugin and compares the groove, lane names, label
and rendered notes. If a field turns out not to be saved, that is a halt, not a quiet format change.

**In Cubase**, `groove-spec.spec.ts` runs in two sessions, as the existing save-and-reopen test
does:

1. On a scratch copy of the fixture project, give the page's own file input the README's groove,
   check the panel says it loaded, record the state, and save the project.
2. Reopen that copy in a fresh Cubase. The state must match, and after playing four bars the MIDI
   probe must hold exactly the README's hits, with its accents louder.

A named perturbation must turn it red, as for the other Cubase tests. It adds about three minutes
to a run of about twelve; the limit is 45.

**The definition of done needs a named run.** The nightly runs `main`, so proving it before the
merge means pushing this branch and starting that workflow on it by hand, on the Windows machine.
There would be two runs: one normal, and one with the perturbation, which must fail. The failing
run opens or comments on the repository's "Cubase nightly failure" issue, as any red run does; I
would say so there and close it.

## The guide

A section, **Playing a Groove Spec**, in *Using Poly*, after the scenes. It says what a groove spec
is and links to the language; how to load one in the plugin and in the browser; what `Go back`
does; and what Poly refuses, with its limits. Its example is the README's groove, held in one file
that the page shows and a test loads, so they cannot drift.

A new page was the alternative. The guide numbers its chapters around music, and this is one
feature of the instrument.

The project README gains a line in its feature list. The changelog's M001 and M002 entries stop
saying that the plugin cannot load a spec.
