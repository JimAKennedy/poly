# Spec Delta

## ADDED Requirements

### Requirement: Accent strengths are shown and set
The editor SHALL show the strength of each accent, and a person SHALL be able to choose any
of four strengths, which are those of a spec's four levels, or none.

#### Scenario: A loaded minor accent
- **WHEN** a spec with a major and a minor accent is loaded
- **THEN** the two look different, and neither changes until a person changes it

#### Scenario: Stepping through
- **WHEN** a person activates an accent repeatedly, by mouse or keyboard
- **THEN** it passes through each strength and then off

## MODIFIED Requirements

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
