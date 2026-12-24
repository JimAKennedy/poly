import { readFileSync } from 'node:fs';

import { test, expect } from '@playwright/test';

import {
  EXAMPLE,
  GrooveContractError,
  applyMutation,
  expectedHits,
  hitFindings,
  requireLoaded,
  savedParts,
  stateFindings,
} from './groove-contract';
import type { ProbeNote } from './probe-assert';

// groove-spec M003/S02 unit tests. No Cubase: what decides pass or fail is checked here, and
// groove-spec.spec.ts is the half that needs the runner.

const played = (): ProbeNote[] =>
  expectedHits().map((h) => ({
    type: 'noteOn',
    ppq: h.pulse / 4,
    pitch: h.pitch,
    velocity: (h.accented ? 108 : 80) / 127,
    channel: 0,
  }));
const at = (notes: ProbeNote[], ppq: number, pitch: number) =>
  notes.findIndex((n) => n.ppq === ppq && n.pitch === pitch);

const state = () => ({
  preset: 'groove-spec',
  seed: 0,
  macros: { density: 0.5 },
  lanes: ['kick', 'snare', 'hat'].map((name) => ({ name, accents: [1, 0], cells: null })),
  tempo: 120,
});

test.describe('the notes', () => {
  test('four bars of the groove have nothing wrong, with or without a tail', () => {
    expect(expectedHits()).toHaveLength(4 * 18);
    expect(hitFindings(expectedHits(), played())).toEqual([]);
    const tail = { ...played()[0], ppq: 16 };
    expect(hitFindings(expectedHits(), [...played(), tail])).toEqual([]);
  });

  test('a hit that is missing, added, moved, doubled or off the grid is named', () => {
    const without = played();
    without.splice(at(without, 5, 36), 1);
    expect(hitFindings(expectedHits(), without)).toEqual(['pitch 36 at pulse 20 is missing']);

    const added = [...played(), { ...played()[0], ppq: 0.25 }];
    expect(hitFindings(expectedHits(), added)).toEqual(['pitch 36 at pulse 1 is not in the groove']);

    const moved = played();
    moved[at(moved, 1, 38)].ppq = 1.25;
    expect(hitFindings(expectedHits(), moved)).toEqual([
      'pitch 38 at pulse 4 is missing',
      'pitch 38 at pulse 5 is not in the groove',
    ]);

    expect(hitFindings(expectedHits(), [...played(), played()[0]])).toEqual(['pitch 36 at pulse 0 sounds twice']);

    const late = played();
    late[at(late, 1, 38)].ppq = 1.01;
    expect(hitFindings(expectedHits(), late)).toEqual([
      'pitch 38 at ppq 1.01 is on no pulse',
      'pitch 38 at pulse 4 is missing',
    ]);
  });

  test('an accent lost, and one that should not be there, are named', () => {
    const notes = played();
    notes[at(notes, 0, 36)].velocity = 80 / 127;
    notes[at(notes, 1, 36)].velocity = 108 / 127;
    expect(hitFindings(expectedHits(), notes)).toEqual([
      'pitch 36 at pulse 0 is not accented',
      'pitch 36 at pulse 4 is accented',
    ]);
  });

  test('no capture, and one that stops short, are not passes', () => {
    expect(() => hitFindings(expectedHits(), [])).toThrow(GrooveContractError);
    const threeBars = played().filter((n) => n.ppq < 12);
    expect(hitFindings(expectedHits(), threeBars)).toHaveLength(18);
  });

  test('ps25-move-hit makes the right notes fail, alone or in a list', () => {
    expect(applyMutation(expectedHits(), undefined)).toEqual(expectedHits());
    expect(applyMutation(expectedHits(), 's01-perturb-state')).toEqual(expectedHits());
    for (const knob of ['ps25-move-hit', 's01-perturb-state, ps25-move-hit'])
      expect(hitFindings(applyMutation(expectedHits(), knob), played())).toEqual([
        'pitch 36 at pulse 5 is missing',
        'pitch 36 at pulse 4 is not in the groove',
      ]);
  });
});

test.describe('the state', () => {
  test('what the load set is compared, and the tempo is not', () => {
    expect(stateFindings(savedParts(state()), savedParts({ ...state(), tempo: 90 }))).toEqual([]);
  });

  test('each value that changed is named', () => {
    const back = state();
    back.preset = 'Init';
    back.lanes[0].accents[0] = 0;
    back.lanes.pop();
    const findings = stateFindings(savedParts(state()), savedParts(back));
    expect(findings.map((f) => f.split(':')[0])).toEqual(['state.preset', 'state.lanes.0.accents.0', 'state.lanes.2']);
  });

  test('a session that never loaded the example cannot be saved as if it had', () => {
    expect(() => requireLoaded(state())).not.toThrow();
    expect(() => requireLoaded({ ...state(), preset: 'Init' })).toThrow(GrooveContractError);
    expect(() => requireLoaded({ ...state(), lanes: [] })).toThrow(GrooveContractError);
  });

  test('the example is where the guide keeps it', () => {
    expect(Object.keys(JSON.parse(readFileSync(EXAMPLE, 'utf-8')).ensemble.lanes)).toEqual(['kick', 'snare', 'hat']);
  });
});
