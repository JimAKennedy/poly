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
