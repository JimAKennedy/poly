---
class: gated
---

# M002/S02 design — a person loads a file and reads what happened

Covers PS21 to PS23, on top of `M002-S01-design.md`.

## Approaches

1. **A `Load` button in the header, and the whole window as a drop target** (chosen). The header
   has 174 pixels free at full width and the button needs about 55.
2. An entry at the top of the preset menu. It uses no header space, but few people would look
   there, and the menu is hidden while Morph is selected.
3. Dropping only. It cannot be done by keyboard.

## Design

**Telling files apart.** A file is MIDI if it starts with the four bytes `MThd` or its name ends
in `.mid` or `.midi`. MIDI dropped on a lane does what it does today. MIDI dropped anywhere else
says to drop it on a lane. Anything else is read as a spec, wherever it is dropped.

**One panel under the header** says what happened. It covers the top of the lanes and moves
nothing.

```
Loaded my-groove into scene A.                              [Go back] [Close]
  Lane "a-very-long-name" is shown as "a-very-long-nam", because names are cut to 15 characters.

my-groove.json was not loaded. Nothing has changed.                   [Close]
  lane 'seven-by-eleven' needs a period of 77 pulses; this engine's limit is 64
  Line 1, column 2: ...
```

Every refusal is listed; the panel scrolls when they are many. Its text is set as text, never as
markup. It is announced to screen readers, and Go back and Close are ordinary buttons. Escape
closes it when it has the focus.

**The preset label** shows the file's name without its ending, since the old preset's name would
be wrong. Going back restores the old label.

**Sounds** need no change: the preview picks a sample by the lane's note first, and the engine
gives each loaded lane its note. A test checks the samples the README's lanes get.

**The contract with the page's hosts.** Two actions, `loadSpec` with the file's bytes and name,
and `undoSpec`, and one window event, `polySpecResult`, which follows the existing
`polyExportResult`. A `canLoadSpec` capability is true only for the WebAssembly host. The mock
host has no groove-spec library, so there the button is disabled and says why. The plugin hides
it until M003. The bridge schema gains both actions.

## Testing

Browser tests drop and choose the README's groove and compare its three lanes with the hits the
README lists; read the 77-pulse and not-JSON messages; load a file whose name and lanes contain
markup; go back by keyboard; drop a `.mid`; and edit a loaded lane and find the new hit in the
rendered notes.
