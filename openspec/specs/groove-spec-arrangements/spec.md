# groove-spec-arrangements Specification

## Purpose

How Poly plays a groove spec that has an arrangement, called a piece here, and how a person
loads, follows, saves and exports it.

## Requirements

### Requirement: Exact arrangement
Poly SHALL play the entries of an arrangement in order, each for exactly its length, with
pulse 0 of every lane of its passage at the entry's own start. A lane that a passage does
not play SHALL be silent in it.

#### Scenario: The README's piece
- **WHEN** passage A for 8 bars, B for 12 and A for 4 is rendered
- **THEN** every hit and accent falls where groove-spec places it, and none falls elsewhere

#### Scenario: A passage in another meter
- **WHEN** a 7/8 passage lies between 4/4 passages
- **THEN** the passage after it starts where the 7/8 passage ends, on its own pulse 0

#### Scenario: A pattern longer than its entry
- **WHEN** an entry ends before a lane's pattern does
- **THEN** the pattern is cut off there and starts afresh in the next entry that plays it

### Requirement: The song position decides
What a piece plays at a song position SHALL NOT depend on where playback started, on the
size of audio blocks, or on what played before.

#### Scenario: Starting in the middle
- **WHEN** playback starts inside the second entry
- **THEN** the notes from there are those that playing from the start gives

#### Scenario: Random block sizes
- **WHEN** a piece is rendered in blocks of random sizes
- **THEN** the notes are those of one long block, with none lost or doubled at an entry's edge

### Requirement: No note is left sounding
Every note a piece starts SHALL end, whichever entry it started in.

#### Scenario: A note across an entry's edge
- **WHEN** a note starts just before its entry ends, or the piece ends
- **THEN** its note-off is sent

### Requirement: A chosen start
A piece SHALL start at a bar of the song that a person can choose, bar 1 unless changed, and
SHALL be silent before it.

#### Scenario: A count-in
- **WHEN** a piece is set to start at bar 3
- **THEN** bars 1 and 2 are silent, and the first entry starts at bar 3

### Requirement: The end of a piece
A piece SHALL be silent after its last entry, or start again there if repeat is on. Repeat
SHALL be off unless a person turns it on.

#### Scenario: Played once
- **WHEN** the song goes on past the last entry with repeat off
- **THEN** the piece plays nothing more

#### Scenario: Repeating
- **WHEN** repeat is on
- **THEN** the first entry starts exactly where the last one ends, every time

### Requirement: Stated limits
Poly SHALL refuse an arrangement of more than 8 passages or 64 entries, or longer than its
stated greatest length, naming what the piece needs and what Poly has.

#### Scenario: Nine passages
- **WHEN** a spec has nine passages
- **THEN** it is refused, and the reason names 9 and 8

#### Scenario: An endless entry
- **WHEN** an entry lasts a billion bars
- **THEN** the spec is refused for its length

### Requirement: A lane is one lane throughout
A lane SHALL keep its name and its note in every passage, and the limit of 8 lanes SHALL
count every lane of the document.

#### Scenario: A lane in two passages
- **WHEN** two passages play `kick`
- **THEN** it has the same note and name in both

### Requirement: A piece stands beside the scenes
A person SHALL be able to choose whether the scenes or the piece plays. A piece SHALL NOT
change a scene, the scene chain, or the meaning of saved scene automation.

#### Scenario: Loading a piece
- **WHEN** an arrangement is loaded
- **THEN** the piece is chosen, and both scenes and the chain are unchanged

#### Scenario: Saved automation
- **WHEN** a project saved before pieces existed automates the scene selector
- **THEN** it selects the same scenes as before

### Requirement: A piece can be followed
Poly SHALL show the passages of a piece, their order and lengths, the lanes of each, and
which entry is playing. It SHALL NOT offer to edit them in place.

#### Scenario: Moving to the next entry
- **WHEN** playback passes from the first entry to the second
- **THEN** the second is shown as playing, with its lanes and their positions

### Requirement: Copying a passage to a scene
A person SHALL be able to copy a passage to scene A or B, where it is an ordinary groove.

#### Scenario: Copying B
- **WHEN** passage B is copied to scene A
- **THEN** scene A plays B's hits and accents and can be edited, and the piece is unchanged

### Requirement: The same piece in both places
The plugin and the web preview SHALL load the same piece from the same file, or show the
same reasons.

#### Scenario: Same arrangement in both
- **WHEN** one arrangement is loaded in the preview and in the plugin
- **THEN** both render the same notes

### Requirement: A piece is saved with the project
A piece, its start, its repeat and whether it is chosen SHALL survive saving and reopening
the project. A project saved before pieces existed SHALL open and sound as it did.

#### Scenario: Save and reopen
- **WHEN** a piece is loaded, and the project is saved and reopened
- **THEN** the same piece plays

#### Scenario: An older project
- **WHEN** a project saved by an earlier version is opened
- **THEN** no piece is loaded and its scenes play as before

### Requirement: Exporting a piece
MIDI export SHALL write the whole piece once when the piece is chosen.

#### Scenario: Exporting the README's piece
- **WHEN** the README's piece is chosen and exported
- **THEN** the file holds the notes of all three entries, from the first entry's start

### Requirement: A piece is safe on the audio thread
Playing, choosing or receiving a piece SHALL NOT allocate, lock or wait on the audio thread.

#### Scenario: Real-time safety check
- **WHEN** the real-time safety check scans the render path
- **THEN** it finds no violation in the code that plays a piece
