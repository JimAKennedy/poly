# M011 — decisions

Append-only. Every question `/jk:auto` asked before running, every answer, and
every choice taken on the owner's behalf, with each of S01's four measured
answers and how it was measured.

## 2026-10-13 — planning M011/S01

- **Decision:** the spike guest runs **Cubase 15** — **Why:** the spare seat is
  a Cubase 15 licence. Upgrading JIMW1's host from 14 to 15 is not S01's: the
  nightly's fixture `poly-4bar.cpr` is tied to the Cubase version it was saved
  in, so the upgrade is S02's first step, gated on a green nightly on 15 before
  the guest is built to match.
- **Decision:** the spike guest is installed from the **Windows 11 Enterprise
  evaluation** ISO — **Why:** the throwaway then spends no Windows licence.
  S02's guest uses a Pro licence, per the design.
- **Decision:** everything a probe builds is undone — the guest is deleted
  after Cubase is deactivated in it, `polyci` leaves Hyper-V Administrators,
  the Tart VMs are deleted — **Why:** S01 is a spike, and DoD 3 keeps nothing
  built for it. Two things stay, as installed software rather than anything
  built: the Hyper-V feature on JIMW1 if task 2 had to enable it, and `tart`
  with its downloaded base image on the Mac. S02 and S03 need both.

## 2026-10-25 — planning M011/S02, S03, S04

`/jk:auto M011` front-loads the milestone's questions. S01 is planned; the
other three are not, and none can be planned yet.

- **Deferred to the S01 → S02/S03 boundary:** planning S02 and S03. Their
  shape depends on the four answers (S01's DoD 2 amends the design and these
  slices before either starts), so their questions are asked after task 8.
- **Deferred to the S03 → S04 boundary:** cutting a Release that ships
  installers. Measured 2026-10-25 with `gh release list` and `gh release
  view`: the only published Release is `v0.2.0-rc.1`, whose assets are the two
  zips and `SHA256SUMS`, with no `.msi` or `.pkg`. S04's DoD stops and asks
  the owner to cut one; it never tags.

## 2026-12-23 — M011 on hold

- **Decision:** M011 is on hold while the groove-spec programme runs — **Why:**
  the owner chose to switch. No status changed; resume at M011/S01 task 1.
