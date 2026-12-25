# Design — M003/S01, both hosts hold and play a piece

**Requirements:** `groove-spec-arrangements` in `openspec/changes/play-groove-spec-arrangements/`:
*A piece stands beside the scenes*, *A piece is saved with the project*, *No note is left sounding*
and *A piece is safe on the audio thread*. `groove-spec-loading`: *One step back* and *Loading
replaces the active scene only*.

## Choosing what plays

A new host parameter, **Plays**, has two values: Scenes and Piece. The scene selector keeps its
number and its three values, so saved automation means what it did.

- Loading a piece chooses the piece. Loading a groove chooses the scenes, and the piece stays loaded.
- With no piece loaded the scenes play, whatever the parameter says.
- While a piece plays, the chain, morph, macros, seed and Fill Now have no effect on it. The note map
  and MIDI capture work as before.
- A change is heard from the next audio block. Notes already sounding end at their own time.

## Settings and piece are kept apart

The settings are small: the choice, the start and the repeat. They join `SceneState`, and so travel
with the snapshots the plugin already makes for saving and for its page.

The piece is 151,696 bytes, four times the scenes, and never joins those snapshots.

- **To the audio thread** it goes whole, in one message with its settings, through the same
  three-place exchange a scene uses. The audio thread plays it where it lies. It swaps an index and
  copies nothing.
- **For saving**, the message thread keeps its own copy, so the audio thread is not asked for one.
- Projects, pieces and edits carry the numbers that scenes do now, so an old one never lands on a
  newer one.

The cost is about 600 KB of memory for each plugin, reserved when it is created.

Measured on this Mac, optimised build: a piece at every limit renders in about 1 µs a block, no
more than one scene. A block of 64 samples at 48 kHz lasts 1,333 µs.

## Saving

The plugin's state goes to version 23. After what version 22 holds come the settings, and then the
piece if there is one. Only the passages and entries in use are written.

- Versions 1 to 22 load as before, with no piece, the scenes chosen, bar 1 and repeat off.
- On reading, entry times are worked out again from their lengths. A piece with a count, passage or
  length out of range is dropped, and the scenes still load.
- The names of a piece's lanes and passages, its label and its bar counts go in the controller's
  state, which goes to version 4. They are not the scenes' lane names, which a piece leaves alone.

An older Poly refuses a project saved by this one, as it always has with a newer version.

## One way in, one step back

One function loads any document. An arrangement becomes the piece; anything else goes to the selected
scene. A piece can be loaded while Morph is selected, since it replaces no scene.

One record holds what the last load replaced: a groove and its names, or a piece or the lack of one,
and in both cases which was chosen. Going back restores it.

**Start and repeat stay as they are** when one piece replaces another, so that a person can change a
file and load it again. The first piece starts at bar 1 with repeat off.

## The browser

The engine holds the piece, its settings and the record. `poly_render()` plays the piece through the
same `renderPiece()`. The copy of the engine that sounds is given the piece when it changes.

## Proof

- Both hosts play the notes `renderPiece()` gives, in random blocks, and each scene as before.
- State written by version 22 loads and renders the same; each kind of damage is dropped safely.
- Every pairing of groove and piece is loaded and undone.
- A piece is replaced during playback, under the thread checker, and every note-on has a note-off.
- A test fails if the per-block snapshot ever grows to hold a piece.
- The evidence gives the plugin's block time with and without a piece.
