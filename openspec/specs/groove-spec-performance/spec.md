# groove-spec-performance Specification

## Purpose

What Poly plays when it is given a groove spec, and what it refuses to play.

## Requirements

### Requirement: Exact performance
A loaded spec SHALL play exactly the hits of each lane at that lane's pulse, with pulse
0 at the start of the timeline, and SHALL stress exactly its accented hits.

#### Scenario: Psappha
- **WHEN** groove-spec's `psappha` case is loaded and rendered
- **THEN** each lane's rendered onsets are the case's onsets, repeated every 40 sixteenths

#### Scenario: Lanes with different pulses
- **WHEN** a spec has one lane at 1/8 and one at 1/16
- **THEN** each lane's hits fall on its own pulse

### Requirement: Declared capabilities
Poly SHALL declare what it performs in groove-spec's own form: every operator, four accent
levels, arrangements, 8 lanes, a period of 64, and the pulses 1/1, 1/2, 1/4, 1/8 and 1/16.

#### Scenario: Declaration and engine limits agree
- **WHEN** the declaration is compared with the engine's lane and step limits and the plugin's subdivision parameter
- **THEN** every declared value is one that both play exactly

### Requirement: Refusal instead of approximation
Poly SHALL refuse a spec it cannot play exactly, giving every reason groove-spec
reports, and SHALL NOT play an approximation.

#### Scenario: A pulse Poly does not have
- **WHEN** a spec has a lane at 1/12
- **THEN** it is refused, and the reason names the lane and the pulse

#### Scenario: Too many accent levels
- **WHEN** a lane's accent is a list of five patterns
- **THEN** it is refused, and the reason names the lane, 5 and 4

#### Scenario: A meter
- **WHEN** a spec has a meter, and its lanes' accents name levels of it
- **THEN** it loads, and plays the hits and accents groove-spec gives it

#### Scenario: A period beyond 64
- **WHEN** a spec has a lane that needs 77 pulses
- **THEN** it is refused, and the reason names the lane, 77 and 64

### Requirement: Periods are reduced before a lane is filled
Poly SHALL fill a lane from the shortest period after which its hits and accents repeat
together.

#### Scenario: A period written longer than the rhythm
- **WHEN** a lane is written as hits at 0 and 40 of 80
- **THEN** it plays as one hit every 40 pulses

### Requirement: Nothing else changes a hit
A loaded groove SHALL carry no setting that adds, drops, moves or restresses a hit at
random or over time, whatever groove was loaded before it.

#### Scenario: Loaded over a busy groove
- **WHEN** a spec is loaded over a groove with envelopes, humanize, swing and raised macros
- **THEN** it renders as it does over an empty groove, with equal velocities for equal stress

### Requirement: Lane sounds
Poly SHALL give a lane named after one of Poly's own drum names that drum's note, ignoring
case, `-` and `_`, and SHALL give every other lane an unused note in a fixed order, so no
two lanes share a note.

#### Scenario: Known and unknown names
- **WHEN** a spec has lanes `kick`, `b1` and `b2`
- **THEN** `kick` plays note 36 and the others play two different notes, the same on every load

#### Scenario: A drum name in another spelling
- **WHEN** a spec has a lane `Hi-Hat`
- **THEN** it plays note 42

#### Scenario: Two lanes name one drum
- **WHEN** a spec has lanes `hat` and `hihat`, in that order
- **THEN** `hat` plays note 42 and `hihat` plays a different note

### Requirement: Long lane names
Poly SHALL load a spec whose lane name exceeds 15 characters, showing a shortened name
and reporting that it was shortened.

#### Scenario: A long name
- **WHEN** a lane's name has 20 characters
- **THEN** the rhythm loads unchanged and the load reports the shortened name

### Requirement: A spec with no lanes
Poly SHALL load a spec with no lanes as silence.

#### Scenario: The empty spec
- **WHEN** a spec with no lanes is loaded
- **THEN** the groove has one lane, switched off, and renders no events

### Requirement: Untrusted documents are bounded
Loading SHALL finish or refuse within groove-spec's default limits, reporting
`period-too-long` and `too-much-work` like any other refusal, and SHALL NOT exhaust the
WebAssembly engine's fixed memory.

#### Scenario: A document at the work limit
- **WHEN** a document that needs as much work as the limit allows is loaded in the WebAssembly engine
- **THEN** it loads or is refused, and the engine still renders afterwards

#### Scenario: A file over 64 KB
- **WHEN** a document larger than 65536 bytes is loaded
- **THEN** it is refused as `too-large` without being read

### Requirement: Loading stays off the audio thread
Reading, evaluating and converting a spec SHALL NOT run on the audio thread.

#### Scenario: Real-time safety check
- **WHEN** the real-time safety check scans the render path
- **THEN** it finds no call into groove-spec or the loader

### Requirement: Accent levels are heard
Poly SHALL play each accent level of a spec at its own velocity, a stronger level louder
than a weaker one and every level louder than an unaccented hit. A level SHALL have the same
velocity in every lane and every document.

#### Scenario: A major and a minor accent
- **WHEN** a lane has an accent list of two patterns
- **THEN** hits of the first play louder than hits of the second, which play louder than the rest

#### Scenario: One level
- **WHEN** no accent in a document has more than one level
- **THEN** its accents play at the velocity of level 1 in any other document

#### Scenario: Lanes with lists of different lengths
- **WHEN** one lane has two accent levels and another has one
- **THEN** level 1 has the same velocity in both
