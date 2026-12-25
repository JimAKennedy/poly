# M003 — A person loads and follows a piece

**Review-gate report.** Generated from the ledger, `git log`, the evidence files and
`M003-decisions.md`. `/jk:ship` is the next step, and it is the owner's to take.

**Vision:** A person loads a piece in the browser or in Cubase, sees which passage is playing,
and finds it there when they reopen the project.

**Branch:** `milestone/M003-load-and-follow-pieces`, pushed for the Cubase runs, no pull request ·
**Ledger:** `docs/plans/groove-spec-v2/ledger.md`

## The result

A person drops a groove-spec file with an arrangement on Poly, in Cubase or in the browser, and it plays:
its passages in order, each for its own length. The window shows which passage is playing and its steps.
The piece starts at a chosen bar, plays once or repeats, and is saved with the project. Any passage can be
copied to a scene and edited, and Export writes the whole piece as MIDI. The scenes stay as they were.

The guide explains it with an example that the tests load. Cubase 14 on Windows saved, reopened and played
that example, and jumped into its middle, with every note right.

## Slices

| Slice | Title | Rows | Status |
|---|---|---|---|
| M003/S01 | The plugin and the browser's engine hold and play a piece | GV14, GV15, GV16, GV17, GV18, GV19 | done |
| M003/S02 | A person loads a piece and follows it | GV20, GV21, GV22, GV23, GV24 | done |
| M003/S03 | A passage goes to a scene, and a piece goes to MIDI | GV25, GV26, GV27 | done |
| M003/S04 | Cubase keeps it, and the guide explains it | GV28, GV29, GV30 | done |

## Look at these twice

1. **Projects are saved in a new state version, 23.** Older projects open as before. An older Poly
   refuses a project saved with this one, as it does for every new state version.
2. **The header changed for everyone**, piece or not, after your picture of it in Cubase. You have tried
   that build. You have not tried the build with S03, which copies passages and exports pieces.
3. **The first Cubase run failed through a mistake in the test**, which had the test project's right locator
   at the wrong bar. The runs you allowed were then used up, and you allowed a third. The three are in
   `evidence/M003-S04.md`.
4. **The browser's engine is 538,969 bytes, from 515,104 on `main`**, about 5% more.
5. **Not tested by a machine:** the line that sends the song's tempo to the header, Windows' own font in the
   header, and the plugin's save window when a piece is exported.
6. **Seen and left alone, all but the last older than this milestone:**
   - a signed overflow in the migration of lane rotations from before state version 16, which the fuzzer found
   - a project that arrives in the same audio block as a parameter change wins over it
   - the plugin refuses to save twice with no audio block in between
   - long preset names are cut off in the plugin's header but not in the preview's
   - exported MIDI files carry no time signature
   - the status line can read "beat 2 of 1.5" when an entry ends partway through a beat

## Definition of done

**M003/S01**

- [x] The plugin and the browser's engine play a piece with the notes M002 proved, and a separate
      switch chooses it or the scenes
- [x] Saving and restoring keeps the piece, its start, its repeat and the choice
- [x] State saved by earlier versions loads and renders as before, and so does automation of the
      scene selector
- [x] Going back restores what a load replaced, for every pairing of groove and piece
- [x] No piece is copied on the audio thread in every block

**M003/S02**

- [x] A person loads the README's piece by dropping or choosing it, in the preview and the plugin,
      and hears it
- [x] The page shows the passages, the order and lengths, the lanes of each, and the entry that is
      playing
- [x] The start and repeat can be set by mouse and keyboard
- [x] No control that would edit a passage is offered while a piece is shown
- [x] Poly declares arrangements, and the shared test set gives the same notes or reasons in both
      places

**M003/S03**

- [x] A person copies a passage to scene A or B, and edits and hears it there, with the piece
      unchanged
- [x] Exporting with a piece chosen writes the whole piece once, at its own length
- [x] Exporting with the scenes chosen writes what it wrote before

**M003/S04**

- [x] A piece loaded in Cubase plays the same after save and reopen, and from the middle, shown by
      a named nightly run
- [x] The guide says how to load and follow a piece, what Poly's limits are, and how it differs from
      the scene chain
- [x] The changelog and README say that Poly plays pieces
- [x] The evidence says whether version 2 of the language needs changing

## Validation

Each token's last run in the slice. "Extra" means that the slice does not owe it.

| Token | S01 | S02 | S03 | S04 |
|---|---|---|---|---|
| `format` | exit 0 | exit 0 | exit 0 | exit 0 |
| `unit` | exit 0, 862 passed | exit 0, 873 passed | exit 0, 882 passed | exit 0, 882 passed |
| `webui-e2e` | exit 0, 460 passed | exit 0, 485 passed | exit 0, 489 passed | exit 0, 489 passed (extra) |
| `e2e` | not run | exit 0 | exit 0, 224 passed | exit 0, 224 passed (extra) |
| `cubase-harness` | not run | not run | not run | exit 0, 87 passed |
| `rt-safety` | exit 0 | exit 0 (extra) | exit 0 (extra) | exit 0 (extra) |
| `guards` | exit 0 | exit 0 | exit 0 | exit 0 (extra) |
| `site-unit`, `doc-conformance` | exit 0 (extra) | exit 0 (extra) | exit 0 (extra) | exit 0 |
| `doc-discipline` | exit 0 | exit 0 | exit 0 | exit 0 |

The Cubase nightly passed on this branch in
[run 51704431955](https://github.com/JimAKennedy/poly/actions/runs/51704431955), and failed on purpose in
[run 51701393589](https://github.com/JimAKennedy/poly/actions/runs/51701393589).

## After it is merged

groove-spec's next milestone waited for Poly to perform version 2. The language's meaning needs no change
(`evidence/M003-S04.md`). You lift the hold in groove-spec's own repository.

## Traceability

The commits are named by subject, because the squash merge replaces their SHAs.

- docs(plans): design M003 and plan M003/S01 — M003/S01 — GV14, GV15, GV16, GV17, GV18, GV19
- feat(engine): load any groove-spec document, and go back — M003/S01 — GV16, GV17
- feat(engine): saved state holds a piece and its settings — M003/S01 — GV15
- feat(plugin): the audio thread plays a piece beside the scenes — M003/S01 — GV14, GV18, GV19
- feat(plugin): load, save and undo a piece — M003/S01 — GV15, GV16, GV17
- feat(webui): the browser preview plays a piece — M003/S01 — GV14, GV16, GV17, GV19
- docs: how Poly holds, plays and saves a piece — M003/S01 — GV14, GV15, GV16, GV17, GV18, GV19
- docs: a piece in Cubase — M003/S01 — GV14, GV15
- docs(plans): plan M003/S02 — M003/S02
- feat(engine): where a piece is, and what it holds, for the page — M003/S02 — GV21
- feat(plugin): tell the page about a piece, and take its choices — M003/S02 — GV21, GV22
- feat(webui): the preview knows its piece and takes choices about it — M003/S02 — GV21, GV22
- feat(webui): a person follows a piece — M003/S02 — GV21, GV22
- feat(engine): Poly declares that it plays arrangements — M003/S02 — GV20, GV23
- docs: a person follows a piece — M003/S02 — GV20, GV21, GV22, GV23
- fix(webui): a piece's kick sounds like a kick — M003/S02 — GV21
- fix(webui): the header has room for what it shows — M003/S02 — GV21
- docs(plans): plan M003/S03 — M003/S03
- feat(engine): copy a passage to a scene, and write a piece as MIDI — M003/S03 — GV25, GV27
- feat(plugin): copy a passage to a scene, and export a piece — M003/S03 — GV25, GV27
- feat(webui): copy a passage to a scene — M003/S03 — GV25, GV26
- docs: copying a passage, and exporting a piece — M003/S03 — GV25, GV26, GV27
- docs(plans): plan M003/S04 — M003/S04
- test(cubase): a piece is saved, reopened, and played from its middle — M003/S04 — GV28
- docs: the guide explains pieces, and the README and changelog say Poly plays them — M003/S04 — GV29
- test(cubase): the piece starts where the right locator falls in its second entry — M003/S04 — GV28
- docs(plans): record the runs in Cubase, and what groove-spec needs — M003/S04 — GV28, GV30
- docs(plans): Cubase keeps a piece, and M003/S04 is done — M003/S04 — GV28, GV30

**Untraced commits:** none. The commit that adds this report is not listed.

## Decisions

The contents of `M003-decisions.md`:

### 2026-12-24 — planning M003, all slices

- **Q:** Do you approve the designs `M003-S01-design.md`, `M003-S02-design.md` and
  `M003-S03-S04-design.md`? — **A:** Approve all. This confirms the two decisions the change's design
  had only proposed: a separate parameter chooses scenes or piece; loading a piece chooses it, and
  loading a groove chooses the scenes and keeps the piece.
- **Q:** Should the piece's view replace the lanes, or sit in a strip above them? — **A:** Replace the
  lanes.
- **Q:** May the branch be pushed, and the Cubase nightly started on it twice, the second run meant to
  fail and to post on the "Cubase nightly failure" issue? — **A:** Yes, both runs.
- **Q:** Should the run pause at the end of S02, so that you can try it? — **A:** Yes, with a test build
  installed on this Mac and the present plugin kept as a backup.
- **Deferred:** what the owner says after trying it. It waits at the end of M003/S02.
- **Decision:** S01 and S02 are architectural, with a design each; S03 and S04 are bounded and share
  one — **Why:** the first two change saved state, the audio thread's exchange and the page's
  messages. The others extend what exists by then.
- **Decision:** S02, S03 and S04 are planned when the slice before each is done — **Why:** their plans
  name functions that earlier slices create. Their designs are approved, so nothing else waits.

### 2026-12-24 — planning M003/S02

- **Decision:** the page is told what a piece holds by one function in the engine, used by both
  hosts — **Why:** two descriptions could differ, and a test would have to find it.
- **Decision:** the piece's view is a file of its own, `webui/piece-view.js` — **Why:** `ui.js` is over
  2,000 lines, and the view needs nothing from it but the host.
- **Decision:** the start and repeat are not parameters a host can automate — **Why:** the design makes
  them settings of the project. Choosing scenes or piece is a parameter.

### 2026-12-24 — in flight, M003/S02

- **Decision:** beside a piece, "bars to align" is hidden too — **Why:** it says how a scene's lanes
  line up, and would be wrong of a piece.
- **Decision:** a lane whose loop fits the bar is drawn as often as it fits; any other is drawn once,
  and turns on its own — **Why:** the engine shortens a lane to its shortest loop, so a kick on every
  beat arrives as four steps. Drawn once it would not stand under the hat.
- **Decision:** beside a piece, the result of loading a file lies at the bottom — **Why:** at the top
  it covered the start box and the entries.
- **Decision:** the note map's list of lanes shows the piece's notes, and the "No sound?" banner
  follows the piece — **Why:** both would have described the scenes.
- **Decision:** a control that is switched off in the browser now lets Tab through — **Why:** it kept
  the keyboard for good, at "8 bars" in the header, so Repeat could not be reached. This was so before.
- **Decision:** the preview picks a piece's samples by its lanes' names, as it does a groove's — **Why:**
  by note alone, a piece's kick was played by a cajon.

### 2026-12-24 — the pause at the end of M003/S02

- **The owner said**, with a picture of the plugin in Cubase: the top of the screen is untidy, and is to be
  tidied before going on.
- **Decision:** the header stays one row where it fits and takes a second where it does not —
  **Why:** the lanes keep their height in the plugin, and a wider font, as on Windows, cannot push one
  control over another.
- **Decision:** the plugin's frames carry the song's tempo — **Why:** the same picture showed 0.0 BPM.
  The state message always said 0.
- **Q:** Does everything look and sound right, so that S03 can start? — **A:** Yes. Asked with the new
  header installed in Cubase.

### 2026-12-24 — planning M003/S03

- **Decision:** going back after a copy restores the scene and what was chosen, and leaves the selected
  scene as it is — **Why:** the same as after a loaded groove, and the piece is what plays then.
- **Decision:** the exported file ends where the piece ends, silence included — **Why:** "at its own
  length"; a DAW would otherwise make the clip shorter than the piece.
- **Decision:** the message after a load or a copy lies at the bottom of the window, also beside the
  scenes — **Why:** at the top it hid the lanes' names and the buttons that open them, just when it says
  that the passage can be edited.

### 2026-12-24 — planning M003/S04

- **Decision:** Cubase jumps to its right locator, by one new command of the test's remote — **Why:** the
  remote could only go to the left locator, where the song starts. The right one lies inside the second
  entry.
- **Decision:** the piece starts at a bar other than the first there, with Repeat on — **Why:** the project then has to keep
  settings that are not the defaults.
- **Decision:** after the first Cubase run, the piece starts there at bar 5 and not at bar 2 — **Why:** the
  fixture's right locator turned out to be at bar 9, not at bar 5 as planned. From bar 5, bar 9 lies in
  the second entry again.
- **Q:** May a third Cubase nightly run start on this branch, with no deliberate error, and issue #434 be
  closed if it passes? — **A:** Yes. The first of the two runs allowed had found the wrong bar.
