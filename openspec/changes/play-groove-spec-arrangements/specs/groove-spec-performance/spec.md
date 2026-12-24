# Spec Delta

## ADDED Requirements

### Requirement: Accent levels are heard
Poly SHALL play each accent level of a spec at its own velocity, a stronger level louder
than a weaker one and every level louder than an unaccented hit. One level SHALL sound the
same in every lane of a document.

#### Scenario: A major and a minor accent
- **WHEN** a lane has an accent list of two patterns
- **THEN** hits of the first play louder than hits of the second, which play louder than the rest

#### Scenario: One level
- **WHEN** no accent in a document has more than one level
- **THEN** it plays at the velocities it had before Poly played several levels

#### Scenario: Lanes with lists of different lengths
- **WHEN** one lane has two accent levels and another has one
- **THEN** level 1 has the same velocity in both

## MODIFIED Requirements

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
