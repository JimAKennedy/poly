# complement-lanes Specification

## Purpose

What a lane plays when it is derived from another lane as that lane's complement.

## Requirements

### Requirement: Complement follows the source's played pattern
A lane whose `kotekanSourceLane` names a valid source SHALL derive its pattern from the
steps that source plays: its `fixedPattern` over its fixed length in timeline mode, and
its Euclidean pattern otherwise.

#### Scenario: Source plays a fixed pattern
- **WHEN** a lane complements a timeline lane whose fixed pattern is the 40-pulse *Psappha* sieve, with no overlap
- **THEN** each of the 40 steps sounds in exactly one of the two lanes

#### Scenario: Fixed length differs from the cycle's steps
- **WHEN** the source's fixed pattern is 16 steps long and its `cycle.steps` is 4
- **THEN** the complement is taken over all 16 steps

### Requirement: Agreeing sources are unchanged
A complement whose source's played pattern equals its Euclidean pattern SHALL render
the same events as before this change.

#### Scenario: Factory presets
- **WHEN** every factory preset is rendered at its shipped macros and at both ends of density and complexity
- **THEN** every event is identical to the output before the change
