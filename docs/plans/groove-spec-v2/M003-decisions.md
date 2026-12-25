# Decisions — M003

Every question asked while planning this milestone, its answer, and every choice made on the
owner's behalf. Append only.

## 2026-12-24 — planning M003, all slices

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

## 2026-12-24 — planning M003/S02

- **Decision:** the page is told what a piece holds by one function in the engine, used by both
  hosts — **Why:** two descriptions could differ, and a test would have to find it.
- **Decision:** the piece's view is a file of its own, `webui/piece-view.js` — **Why:** `ui.js` is over
  2,000 lines, and the view needs nothing from it but the host.
- **Decision:** the start and repeat are not parameters a host can automate — **Why:** the design makes
  them settings of the project. Choosing scenes or piece is a parameter.

## 2026-12-24 — in flight, M003/S02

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

## 2026-12-24 — the pause at the end of M003/S02

- **The owner said**, with a picture of the plugin in Cubase: the top of the screen is untidy, and is to be
  tidied before going on.
- **Decision:** the header stays one row where it fits and takes a second where it does not —
  **Why:** the lanes keep their height in the plugin, and a wider font, as on Windows, cannot push one
  control over another.
- **Decision:** the plugin's frames carry the song's tempo — **Why:** the same picture showed 0.0 BPM.
  The state message always said 0.
- **Q:** Does everything look and sound right, so that S03 can start? — **A:** Yes. Asked with the new
  header installed in Cubase.

## 2026-12-24 — planning M003/S03

- **Decision:** going back after a copy restores the scene and what was chosen, and leaves the selected
  scene as it is — **Why:** the same as after a loaded groove, and the piece is what plays then.
- **Decision:** the exported file ends where the piece ends, silence included — **Why:** "at its own
  length"; a DAW would otherwise make the clip shorter than the piece.
- **Decision:** the message after a load or a copy lies at the bottom of the window, also beside the
  scenes — **Why:** at the top it hid the lanes' names and the buttons that open them, just when it says
  that the passage can be edited.

## 2026-12-24 — planning M003/S04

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
