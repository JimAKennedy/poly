# groove-spec-loading Specification

## Purpose

How a person loads a groove spec file, in the web preview and in the plugin.

## Requirements

### Requirement: Loading a file in the web preview
The web preview SHALL load a spec file that a person drops on it or chooses.

#### Scenario: The README's groove
- **WHEN** a person drops the final document of groove-spec's README on the preview
- **THEN** its three lanes appear with their names and play

### Requirement: Refusals are shown in words
A refused file SHALL show every reason in words, with the lane or the place in the file.

#### Scenario: A 77-pulse sieve
- **WHEN** a person loads a spec whose lane needs 77 pulses
- **THEN** they read which lane needs 77 and that Poly has 64

#### Scenario: A file that is not JSON
- **WHEN** a person loads a file that is not JSON
- **THEN** they read the line and column where reading stopped

### Requirement: A refused file changes nothing
A refused file SHALL leave the current groove, its lane names and its playback untouched.

#### Scenario: Refused while playing
- **WHEN** a file is refused while a groove plays
- **THEN** the same groove goes on playing

### Requirement: One step back
After a spec loads, a person SHALL be able to put back what was there before: the groove it
replaced, or the piece it replaced or the absence of one, and whether the scenes or the
piece was chosen.

#### Scenario: Putting a groove back
- **WHEN** a person loads a spec and then goes back
- **THEN** the previous groove, with its lane names, is restored exactly

#### Scenario: Going back from a first piece
- **WHEN** a person loads an arrangement with no piece loaded, and then goes back
- **THEN** no piece is loaded and the scenes are chosen

### Requirement: Loading replaces the active scene only
Loading a spec without an arrangement SHALL replace the active scene and choose the scenes.
It SHALL leave the other scene, the scene chain and any loaded piece as they were.

#### Scenario: Loading into scene A
- **WHEN** a spec is loaded while scene A is active
- **THEN** scene B and the chain are unchanged

#### Scenario: Loading a groove while a piece is chosen
- **WHEN** a spec without an arrangement is loaded while a piece is chosen
- **THEN** the groove is heard, and the piece can be chosen again

### Requirement: A loaded spec is an ordinary groove
A loaded spec without an arrangement SHALL be editable like any other groove, and Poly
SHALL NOT keep the formulas of any spec.

#### Scenario: Editing after loading
- **WHEN** a person switches a step on in a loaded lane
- **THEN** that step plays

### Requirement: Loading a file in the plugin
The plugin SHALL load a spec with the same action, messages and resulting groove as the
web preview.

#### Scenario: Same file in both
- **WHEN** the same file is loaded in the preview and in the plugin
- **THEN** both hold the same groove, or show the same reasons

### Requirement: A loaded groove is saved with the project
A groove loaded from a spec SHALL survive saving and reopening the DAW project.

#### Scenario: Save and reopen
- **WHEN** a spec is loaded, and the project is saved and reopened
- **THEN** the same hits and accents play

### Requirement: Accent strengths are shown and set
The editor SHALL show the strength of each accent, and a person SHALL be able to choose any
of four strengths, which are those of a spec's four levels, or none.

#### Scenario: A loaded minor accent
- **WHEN** a spec with a major and a minor accent is loaded
- **THEN** the two look different, and neither changes until a person changes it

#### Scenario: Stepping through
- **WHEN** a person activates an accent repeatedly, by mouse or keyboard
- **THEN** it passes through each strength and then off
