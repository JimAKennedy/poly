# Architecture

Poly is split into two layers with a strict isolation boundary:

```mermaid
flowchart LR
  subgraph host["Host (Cubase/VST3)"]
    pc["ProcessContext<br/>Tempo / PPQ<br/>Loop / jumps"]
    midiout["MIDI Event Out"]
  end

  subgraph engine["poly_engine (pure C++, no VST3 deps)"]
    transport["Transport"] --> generator["Lane Generator"]
    generator --> shaping["Dynamic Shaping"]
    shaping --> constraints["Constraints"]
    constraints --> scheduler["Output Scheduler"]
    scheduler --> events["NoteEvent[]"]
  end

  pc --> transport
  events --> midiout
```

- **`poly_engine`** -- pure C++ static library. Zero VST3 or audio-thread dependencies. Compiles and passes all tests without the SDK. Contains: Euclidean generator, envelopes, constraints, scenes, macros, phrase gating, mutation, drift, MIDI capture, and SMF writer. It links [groove-spec](https://github.com/JimAKennedy/groove-spec) privately to read groove documents; no public engine header names a groove-spec type. A document with an arrangement becomes a `Piece`: up to 8 grooves and the order, start and length of each turn, in a block of fixed size kept beside the scenes and never in them. `renderPiece()` plays one from the song position alone. The parameter *Plays* chooses the scenes or the piece.

- **`poly_plugin`** -- VST3 AudioEffect/Processor and EditController. Feeds transport and parameter state to the engine, drains `NoteEvent` output to the host's MIDI event list. A piece is about 150 KB, four times the scenes, so it is not copied in each block as they are. The controller sends it whole through a lock-free slot of its own, and the audio thread plays it where it was written. The processor saves it from a copy the host's thread keeps; the controller saves the names a person sees. The processor publishes the full song position, and the controller works out from it where in the piece the song is, for the page to show.

- **`tests/`** -- off-host unit tests, golden output determinism tests, UI interaction and visual regression tests.

Active work is tracked in the public
[GitHub milestones](https://github.com/JimAKennedy/poly/milestones) and
[CHANGELOG](CHANGELOG.md). [IMPLEMENTATION_PLAN.md](IMPLEMENTATION_PLAN.md)
is the archived Phase 0 planning document — useful as a historical record of
early design intent, not as a current-state reference.
