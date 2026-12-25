---
class: archived
---

# Poly UI Guide

> **Archived (2026-07-28)** — this document describes the native VSTGUI plugin
> window (the fixed 600×870px layout below), which was deleted in M053 S05. The
> shipping UI is now the WebUI editor (`webui/` bundle in a native webview); see
> [Chapter 18 — Editors and Views](../site/src/content/docs/18-editors-and-views.mdx)
> for the current editor workflow. The parameter reference in this file remains
> accurate but is maintained authoritatively in
> [preset-taxonomy.md](preset-taxonomy.md),
> [appendix-parameters.mdx](../site/src/content/docs/appendix-parameters.mdx), and
> [midi-note-mapping.md](midi-note-mapping.md). Do not treat any "plugin window
> layout" or native-widget claim below as current.

Reference for the Poly VST3 plugin interface. Poly is a polymetric drum pattern generator that outputs MIDI.

## Plugin Window Layout

The plugin window is 600 x 870 pixels, laid out top to bottom:

<!-- boxdraw-ok: the block below is a wireframe of the plugin window, drawn
     mostly in plain +--+ ASCII with a few box-drawing characters for the
     nested visualization panels. It is a UI mockup, not an architecture
     diagram; mermaid cannot express a panel layout. Same reasoning as
     docs/euclidean-rhythm-guide.md -- see
     docs/plans/guide-parity/M004-decisions.md. -->

```
+-----------------------------------------------+
|  POLY    [ Select Preset...  ▾ ]        1.0.0  |  Header
+-----------------------------------------------+
|  LANES                                         |
|  Kick       ██████████████████████████  ● L1   |
|  Snare      ████████████████████        ● L2   |  Lane Grid
|  HH Closed  ██████████████████████████  ● L3   |  (interactive)
|  ...                                           |
+-----------------------------------------------+
|  [A] [B] [Morph]  ═══════▓════════   [CHAIN]   |  Scene Bar
+-----------------------------------------------+
|  MACROS                                        |
|  ⟳    ⟳    ⟳    ⟳    ⟳    ⟳            |  Macro Knobs
|  Cmplx Dens Sync Swing Tens Human              |
+-----------------------------------------------+
|  VELOCITY                                      |
|  ██  ██  ██  ██                                |  Velocity Bars
|  L1  L2  L3  L4  L5  L6  L7  L8               |  (read-only)
+-----------------------------------------------+
|  VISUALIZATION                                 |
|  ┌─────────────────┐  ┌──────────┐             |
|  │ Envelope curves  │  │ Phase    │             |  Visualizations
|  │ with markers     │  │ circles  │             |  (read-only)
|  └─────────────────┘  └──────────┘             |
+-----------------------------------------------+
```

---

## Sections

### Header

From left to right: the play button, the song's tempo and time signature, the **preset selector**, the seed, then what plays (**A**, **B**, **Morph**, **Piece**), what sets it up (**Chain**, **Note Map**, **Load**), what gets it out (capture and **Export**), and the bars until all the lanes align. In a plugin the play button is dimmed: the DAW starts and stops the song. When the window is too narrow for one row, the header takes two.

**Preset selector:** Click the dropdown in the center of the header bar. The menu offers:

- **Init (All Lanes)** — resets all parameters to defaults with all 8 lanes active. Use this to return to a clean state after loading a preset.
- **Factory presets** — each loads lane configurations, macro settings, active lane count, and seed in one shot. The full list is grouped by category in [`docs/preset-taxonomy.md`](preset-taxonomy.md); the site guide's appendix documents a curated subset.

After loading, the preset name displays in the header. All knobs, bars, and visualizations update immediately. The whole scene changes at once, between two audio blocks, so no part of the old groove is heard with the new one.

**Per-scene labels:** The header label tracks the *currently selected scene*, because a preset applies to the active scene rather than the plugin as a whole. Loading a preset while Scene A is selected labels Scene A; selecting Scene B shows Scene B's own preset label. During **Morph** the label is blank — a live interpolation of A and B is not itself a named preset. Both scenes default to "Init" until a preset is loaded into each.

**Load:** Reads a [groove spec](https://github.com/JimAKennedy/groove-spec), a rhythm written down as a `.json` file, into the selected scene. Press the button and choose the file, or drop it anywhere on the window. A panel says what happened. When Poly cannot play the file exactly, it gives every reason and changes nothing. **Go back** in the panel restores the scene as it was, until you close the panel, load another file, or choose a preset for that scene. While **Morph** is selected there is no one scene to load into, so choose A or B first. A file with an arrangement replaces no scene: it becomes [a piece](#a-piece). [groove-spec-parameters.md](groove-spec-parameters.md) says what Poly can play.

### A piece

A groove spec can hold several passages and the order to play them in. Load one, and **Piece** in the header is chosen. The piece is shown in place of the lanes:

- **Starts at bar** — the bar of the song where the piece starts. Type a number, or use the arrow keys. Its place is fixed with the song's time signature at that moment, so set it again if you change the time signature.
- **Repeat** — starts the piece again at its end. Otherwise it plays once.
- **The passages in order** — each as wide as it is long. The one that is playing is marked. Choose another to see what is in it; when the song enters the next passage, that one is shown again.
- **The lanes of the passage** — a taller step is a louder one, in the [four accent levels](groove-spec-parameters.md#how-loud-each-accent-is). The outlined step is the one playing.

Lengths are in bars of the passage's own meter, or in beats if it has none.

A piece plays exactly as it was written, so nothing in it can be changed here. To change the piece, edit the file and load it again: the start and Repeat stay as they were. The preset, seed, morph and chain controls change only scenes, and are hidden.

**Copy to A** and **Copy to B** make the passage that is shown an ordinary groove in that scene, and show it there. Every step can then be edited, and the piece stays as it was. The scene's old groove is replaced; **Go back** in the panel restores it.

**Export**, in the plugin, writes the whole piece once while **Piece** is chosen: every passage in order, as long as the piece is, with a track for each lane. Where the piece starts in your song and Repeat make no difference to the file. While a scene is chosen, Export writes that scene for the number of bars in the header.

**A**, **B** and **Morph** bring the scenes back as they were, and **Piece** returns to the piece. The project keeps both.

### Lanes

Eight drum lanes, each representing an independent rhythmic voice. This is the primary interactive area.

| Lane | Name       | Default MIDI Note |
|------|------------|-------------------|
| L1   | Kick       | C1 (36)           |
| L2   | Snare      | D1 (38)           |
| L3   | HH Closed  | F#1 (42)          |
| L4   | HH Open    | A1 (45)           |
| L5   | Tom Hi     | A#1 (46)          |
| L6   | Tom Lo     | D#1 (39)          |
| L7   | Ride       | G#1 (43)          |
| L8   | Crash      | D2 (50)           |

**Controls per lane:**

- **Active toggle** - Click the lane name (left side) to enable/disable the lane. Active lanes show a blue-tinted background; inactive lanes are dark gray.
- **Probability slider** - Click or drag the horizontal blue bar to set the probability (0-100%) that each note in this lane's pattern will trigger. Full bar = always plays; shorter bar = notes are randomly skipped.
- **Phase indicator** - The small colored circle on the right (marked L1-L8) shows a rotating dot that indicates the lane's current position within its rhythmic cycle during playback. Each lane can have a different cycle length, so they rotate at different speeds.

**Hidden parameters** (not visible in the UI, but exposed for DAW automation):

| Parameter        | Range        | Purpose                                        |
|------------------|--------------|------------------------------------------------|
| Base Velocity    | 0-127        | Default velocity for notes in this lane         |
| Emphasis Prob    | 0-100%       | Probability of accented (emphasized) hits       |
| Ghost Floor      | 0-127        | Minimum velocity for ghost notes                |
| Velocity Spread  | 0-100%       | Random velocity variation around base            |
| Swing Amount     | 0-100%       | Swing feel (delays alternate notes)             |
| Humanize         | 0-50 ms      | Random timing offset for natural feel           |
| Note Duration    | 0-4 beats    | Length of MIDI notes                            |
| Tempo Mult       | 0.25x-4.0x   | Per-lane tempo scaling (see Metric Modulation)  |

These parameters can be automated from Cubase's automation lanes or adjusted via the VST3 generic editor.

**Accents**, in an open lane's Pattern tab, are one button per step. Each is filled to its strength:
full for 1, the strongest, down to a thin line for 4, and empty for none.

- **Click**, or press Space or Enter, to step through strengths 1 to 4 and then off.
- **Shift-click**, or press Delete, to clear an accent at once.

On a lane with a base velocity of 64 the strengths play at about 110, 90, 80 and 72. They are the
four accent levels of a [groove spec](groove-spec-parameters.md#how-loud-each-accent-is). An accent
made before Poly had strengths shows as 1 and keeps its loudness until you click it.

### Scene Bar

A horizontal control strip between the lane grid and macros, providing direct access to the scene system without opening the generic editor.

**Controls (left to right):**

- **A / B / Morph buttons** — Select which scene is active. Click A or B for a fixed scene, or Morph to enable crossfading between the two. The active button shows a blue highlight.
- **Morph slider** — When Morph is selected, drag this horizontal slider to blend between Scene A (left) and Scene B (right). The slider shows A/B labels at each end and a blue fill indicating the current morph position. Disabled (dimmed) when A or B is selected directly.
- **CHAIN button** — Opens the chain configuration popover. Highlights blue when the chain is enabled or the popover is open.

#### Chain Configuration Popover

Clicking the CHAIN button opens a full-width overlay below the scene bar with controls for automated scene sequencing:

- **Enable toggle** — ON/OFF button to activate chain playback. When enabled, the chain automatically advances through entries at bar boundaries during playback.
- **Mode selector** — Three buttons to set chain behavior at the end of the sequence:
  - **1-Shot** — Stops at the last entry and holds it
  - **Loop** — Wraps back to the first entry and repeats
  - **PingPong** — Reverses direction at each boundary (A→B→A→B...)
- **Entry list** — Numbered rows (up to 16), each with:
  - **Scene selector** — A / B / Morph buttons to choose which scene plays for this entry
  - **Bars +/−** — Adjust how many bars (1-32) to hold this entry before advancing
- **Add / Remove buttons** — Add a new entry at the end or remove the last entry
- **Close button** (×) — Closes the popover

### Macros

Six rotary knobs that shape the overall groove character. These are high-level controls that influence multiple engine parameters at once.

| Knob         | Default | Effect                                              |
|--------------|---------|-----------------------------------------------------|
| Complexity   | 50%     | Increases rhythmic intricacy across all lanes       |
| Density      | 50%     | Controls how many hits are active in the pattern    |
| Syncopation  | 0%      | Shifts emphasis away from strong beats              |
| Swing        | 0%      | Applies swing feel globally                         |
| Tension      | 0%      | Increases rhythmic unpredictability and conflict    |
| Humanize     | 0%      | Adds timing and velocity imperfections globally    |

**How to use:** Click and drag up/down on any knob to adjust. The blue arc shows the current value. These are the most impactful controls for quickly changing the feel of a pattern.

### Velocity

Eight vertical bar graphs (one per lane, labeled L1-L8) showing the real-time velocity of the most recent note triggered in each lane. Green bars pulse when notes fire during playback. Inactive lanes show no bars.

This section is **read-only** - it's a live monitor, not a control.

### Visualization

Two real-time displays at the bottom of the plugin:

#### Envelope (left panel)

Shows envelope/automation curves for all active lanes overlaid in a single plot. Each lane has a distinct color:

| Lane | Color       |
|------|-------------|
| L1   | Blue        |
| L2   | Orange      |
| L3   | Green       |
| L4   | Red         |
| L5   | Purple      |
| L6   | Teal        |
| L7   | Dark Orange |
| L8   | Light Blue  |

During playback:
- A **vertical line** moves across the plot showing the current phase position for each lane
- A **colored dot** follows along the curve showing the current envelope value
- Multiple lanes overlay in the same plot, each cycling at its own rate

This visualizes how each lane's velocity shaping evolves over its cycle.

#### Phase Alignment (right panel)

A circular display showing concentric rings, one per active lane. A colored dot orbits each ring at the lane's cycle rate.

- Lanes with **shorter cycles** orbit faster
- Lanes with **longer cycles** orbit slower
- When dots align vertically (top), those lanes are "in phase" - their downbeats coincide
- When dots scatter around their rings, the polymetric pattern is at maximum divergence

This is the key visualization for understanding Poly's core concept: independent rhythmic cycles that drift in and out of alignment over time.

---

## Parameters Not in the UI

The following parameters exist and can be automated from Cubase but have no dedicated UI controls in the plugin window:

### Global

| Parameter         | ID  | Range     | Purpose                                |
|-------------------|-----|-----------|----------------------------------------|
| Active Lane Count | 300 | 1-8       | Number of active lanes                 |
| Seed              | 301 | 0-999999  | Random seed for pattern generation     |

### Scenes & Chaining

Scene and chain parameters are now accessible from the **Scene Bar** in the plugin UI (see above). They remain available for DAW automation:

| Parameter         | ID       | Range                     | UI Control                                |
|-------------------|----------|---------------------------|-------------------------------------------|
| Scene Select      | 500      | A / B / Morph             | Scene bar A/B/Morph buttons               |
| Scene Morph       | 501      | 0-100%                    | Scene bar morph slider                    |
| Plays             | 502      | Scenes / Piece            | **Piece** in the header chooses the [piece](#a-piece), and **A**, **B** or **Morph** the scenes. Loading a file chooses what it holds |
| Chain Enable      | 510      | Off / On                  | Chain popover enable toggle               |
| Chain Mode        | 511      | OneShot / Loop / PingPong | Chain popover mode buttons                |
| Chain Length       | 512      | 1-16                      | Chain popover add/remove buttons          |
| Entry N Scene     | 520+     | A / B / Morph             | Chain popover entry scene buttons         |
| Entry N Bars      | 521+     | 1-32                      | Chain popover entry bars +/−              |

Chain parameters are per-entry, with IDs starting at 520. Each entry uses 2 parameter slots (scene, bars), so entry 0 is IDs 520-521, entry 1 is 522-523, etc.

### Metric Modulation (Per-Lane Tempo)

Each lane has a **Tempo Mult** parameter (range 0.25x to 4.0x, default 1.0x) that scales the lane's step grid independently from the host tempo. This is a per-lane core parameter, accessible via DAW automation.

| Multiplier | Effect                                                    |
|------------|-----------------------------------------------------------|
| 0.25x      | Quarter speed — 4x longer between hits                   |
| 0.5x       | Half speed — notes at double the PPQ spacing              |
| 1.0x       | Normal — follows host tempo directly                      |
| 2.0x       | Double speed — hits at half the PPQ spacing               |
| 4.0x       | Quadruple speed — 4x faster than host tempo               |

At 2.0x, a lane plays its pattern in half the time, effectively doubling its rate. At 0.5x, the pattern stretches to double length. Phrase gating stays in absolute PPQ (unscaled) so gating boundaries remain bar-aligned regardless of tempo multiplier. Scene interpolation lerps the multiplier smoothly when morphing between scenes.

### MIDI Export

| Parameter      | ID  | Range    | Purpose                              |
|----------------|-----|----------|--------------------------------------|
| Export Trigger | 600 | Button   | Captures current pattern to MIDI     |
| Capture Length | 601 | 1-32 bars| Length of MIDI capture               |
| Capture Ready  | 602 | Read-only| Indicates capture is complete        |

---

## Presets

<!-- counts-ok: legacy 14-preset table from M025 era; superseded by preset-taxonomy.md and the site's appendix-presets.mdx. Retained here as an early-tradition snapshot; do not extend inline — extend the taxonomy instead. -->

Poly's engine ships a set of factory presets. The list below reflects the original 14-preset roster from milestone M025 and predates the M045 taxonomy expansion. For the current authoritative catalogue see [preset-taxonomy.md](preset-taxonomy.md); the site's [Preset Reference appendix](../site/src/content/docs/appendix-presets.mdx) documents each preset in detail.

| #  | Name              | Style                                              | Active Lanes |
|----|-------------------|----------------------------------------------------|--------------|
| —  | Init (All Lanes)  | Default state, all 8 lanes active                  | 8            |
| 1  | Four on the Floor | Classic club groove with straight hats              | 4            |
| 2  | Polymetric Drift  | Prime-number cycles (3,5,7,11) creating drift       | 4            |
| 3  | Sparse Pulse      | Minimal, spacious groove with gentle ghosts         | 3            |
| 4  | Breakbeat         | Syncopated kick with punchy snare and fast hats     | 4            |
| 5  | Latin Feel        | Clave-inspired with conga, shaker, cowbell          | 4            |
| 6  | Afro-House Phrases| Staggered phrase loops with breathing percussion    | 5            |
| 7  | Reich Phasing     | Two identical patterns gradually phase apart        | 3            |
| 8  | Kotekan Interlock | Balinese interlocking pair (polos and sangsih)      | 4            |
| 9  | Pocket Groove     | J Dilla-style micro-timing with gentle mutation     | 4            |
| 10 | Afrobeat 12/8     | Compound-time groove with timeline bell pattern     | 5            |
| 11 | Balkan Aksak      | 7/8 aksak [2+2+3] with additive cells               | 4            |
| 12 | Bossa Nova        | Clave timeline with ginga micro-timing              | 4            |
| 13 | Carnatic Tala     | Adi tala [4+2+2] with additive cells                | 4            |
| 14 | IDM Glitch        | Irregular additive cells with heavy mutation        | 5            |

**How to access:** Click the preset selector dropdown in the header bar. "Init (All Lanes)" is at the top, separated from the factory presets. Selecting any entry immediately loads all its parameters. The name stays displayed in the header until you select a different one.

**Note:** These presets are not yet registered as a VST3 Program List, so they do not appear in Cubase's own preset browser — use the in-plugin dropdown instead.

---

## Playback

Poly generates MIDI output synchronized to your DAW's transport:

1. **Press Play** in Cubase to start pattern generation
2. The lane phase indicators, velocity bars, and visualizations animate during playback
3. MIDI notes are sent to the track's output - route to a drum VSTi or sampler
4. Patterns are **deterministic**: the same settings + seed + tempo always produce the same output
5. Patterns respond to **tempo changes** and **loop points** in real time

Poly is a MIDI instrument - it generates note data but produces no audio on its own. You need a drum sound source on the same or a linked track.
