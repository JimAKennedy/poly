# M003 — decisions

Append-only. Every question asked while planning and executing M003, its answer, and
every choice made on the owner's behalf.

## 2026-12-24 — planning M003

- **Q:** groove-spec `v2.1.0` is tagged. Should Poly take it now or later? — **A:** Now, as a
  slice of M003 done before the other two. It fixes a crash: in the browser, a file of 32 KB with
  a pattern name of 16,000 characters stops the engine for good. `v2.1.0` limits a name to 128
  characters.
- **Decision:** accent levels and arrangements stay out of M003, and Poly refuses them by name —
  **Why:** the first needs a loudness for each level and the second needs passages played in
  sequence. Each needs its own design, and nothing in M003 depends on them.
- **Decision:** the new slice is `M003/S03`, although it comes first — **Why:** the other two were
  already numbered, and the designs name them.
- **Q:** Do you approve the two M003 designs? — **A:** Approved both, `M003-S01-design.md` and
  `M003-S02-design.md`.
- **Q:** Choosing a preset in the plugin can lose lane changes that arrive between two audio
  blocks. In a test of the processor 16 of 56 presets ended up wrong. Fix it here, or file an
  issue? — **A:** Fix it here, in M003/S01, under a row of its own.
- **Q:** May this branch be pushed to GitHub, and the Cubase nightly started on it twice on the
  Windows machine, once normally and once with a perturbation that must fail? — **A:** Yes. The
  failing run will post on the "Cubase nightly failure" issue.
- **Decision:** M003/S02 is planned when M003/S01 is done — **Why:** its Cubase test uses names
  that slice creates. Its design is approved, so no question waits there.

## 2026-12-24 — executing M003/S01

- **Judgment call:** a scene and a project also win over single-lane edits sent before them that are
  still waiting — **Why:** otherwise a step clicked just before a load lands in the loaded groove,
  which is the mixing the definition of done forbids.
- **Judgment call:** Init now resets the macros in the plugin — **Why:** it follows from sending the
  whole scene, and the UI guide already says that Init resets all parameters.

## 2026-12-24 — planning M003/S02

- **Decision:** the example is one file that the guide shows and offers for download, at
  `site/public/examples/groove-spec.json` — **Why:** a reader can then load the very file they are
  reading about, and one file cannot drift from itself.
- **Decision:** the two Cubase runs come last — **Why:** they then cover the finished branch.
