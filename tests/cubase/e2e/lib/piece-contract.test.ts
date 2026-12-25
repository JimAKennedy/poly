import { readFileSync } from 'node:fs';

import { test, expect } from '@playwright/test';

import {
  EXAMPLE,
  PieceContractError,
  applyMutation,
  expectedHits,
  passFindings,
  pieceParts,
  requirePiece,
} from './piece-contract';
import type { ProbeNote } from './probe-assert';

// groove-spec-v2 M003/S04 unit tests. No Cubase: what decides pass or fail is checked here,
// and piece.spec.ts is the half that needs the runner.

/** What the probe hears from `from` to `to`, in quarter notes, when all is well. */
const heard = (from: number, to: number): ProbeNote[] =>
  expectedHits()
    .filter((h) => h.ppq >= from && h.ppq < to)
    .map((h) => ({ type: 'noteOn', ppq: h.ppq, pitch: h.pitch, velocity: h.velocity / 127, channel: 0 }));
/** The song from its start and a little on, then the jump to quarter note 32. */
const session = () => [...heard(0, 57), ...heard(32, 41)];
const at = (notes: ProbeNote[], ppq: number, pitch: number) =>
  notes.findIndex((n) => n.ppq === ppq && n.pitch === pitch);
const second = (notes: ProbeNote[], ppq: number, pitch: number) =>
  notes.map((n) => n.ppq === ppq && n.pitch === pitch).lastIndexOf(true);

test.describe('what is expected', () => {
  test('nothing before bar 5, then each passage from its own start, then the piece again', () => {
    const kicks = expectedHits().filter((h) => h.pitch === 36 && h.ppq <= 52).map((h) => [h.ppq, h.velocity]);
    expect(kicks).toEqual([
      [16, 110], [18, 64], [20, 110], [22, 64],
      [24, 110], [25.5, 64], [27.5, 110], [29, 64], [31, 110], [32.5, 64], [34.5, 110], [36, 64],
      [38, 110], [40, 64], [42, 110], [44, 64],
      [46, 110], [48, 64], [50, 110], [52, 64],
    ]);
  });

  test('the example has the passages, order and lengths written out here', () => {
    const { passages, arrangement } = JSON.parse(readFileSync(EXAMPLE, 'utf-8'));
    expect(Object.keys(passages)).toEqual(['verse', 'turn']);
    expect(arrangement).toEqual([
      { passage: 'verse', bars: 2 },
      { passage: 'turn', bars: 4 },
      { passage: 'verse', bars: 2 },
    ]);
  });
});

test.describe('the notes', () => {
  test('the right notes have nothing wrong, and small rounding of a velocity is not a fault', () => {
    expect(passFindings(expectedHits(), session())).toEqual([]);
    const rounded = session().map((n) => ({ ...n, velocity: n.velocity + 1 / 127 }));
    expect(passFindings(expectedHits(), rounded)).toEqual([]);
  });

  test('a fault is named with the pass it is in', () => {
    const missing = session();
    missing.splice(at(missing, 25.5, 36), 1);
    expect(passFindings(expectedHits(), missing)).toEqual(['from the start: pitch 36 at 25.5 is missing']);

    const missingLater = session();
    missingLater.splice(second(missingLater, 36, 36), 1);
    expect(passFindings(expectedHits(), missingLater)).toEqual(['after the jump: pitch 36 at 36 is missing']);

    const added = session();
    added.splice(at(added, 16, 36), 0, { ...added[0], ppq: 15, pitch: 36 });
    expect(passFindings(expectedHits(), added)).toEqual(['from the start: pitch 36 at 15 is not in the piece']);

    const twice = session();
    twice.splice(at(twice, 16, 36), 0, { ...twice[at(twice, 16, 36)] });
    expect(passFindings(expectedHits(), twice)).toEqual(['from the start: pitch 36 at 16 sounds twice']);
  });

  test('a strength that is wrong is named, also one level for another', () => {
    const notes = session();
    notes[at(notes, 17, 42)].velocity = 110 / 127;
    expect(passFindings(expectedHits(), notes)).toEqual(['from the start: pitch 42 at 17 has velocity 110, not 90']);
  });

  test('a passage that counts from the song and not from its entry is found', () => {
    const notes = session().map((n) => (n.ppq >= 38 ? { ...n, ppq: n.ppq + 0.5 } : n));
    expect(passFindings(expectedHits(), notes).length).toBeGreaterThan(5);
  });

  test('a capture that proves too little is no pass', () => {
    expect(() => passFindings(expectedHits(), [])).toThrow(PieceContractError);
    expect(() => passFindings(expectedHits(), heard(0, 57))).toThrow(/1 pass/);
    expect(() => passFindings(expectedHits(), [...heard(0, 57), ...heard(16, 41)])).toThrow(/not inside/);
    // Stopping short is reported as the hits it lacks.
    expect(passFindings(expectedHits(), [...heard(0, 52), ...heard(32, 41)])).toContain(
      'from the start: pitch 36 at 52 is missing');
  });

  test('gv28-move-hit makes the right notes fail in both passes, alone or in a list', () => {
    expect(applyMutation(expectedHits(), undefined)).toEqual(expectedHits());
    expect(applyMutation(expectedHits(), 'ps25-move-hit')).toEqual(expectedHits());
    for (const knob of ['gv28-move-hit', 'ps25-move-hit, gv28-move-hit'])
      expect(passFindings(applyMutation(expectedHits(), knob), session())).toEqual([
        'from the start: pitch 36 at 33 is missing',
        'from the start: pitch 36 at 32.5 is not in the piece',
        'after the jump: pitch 36 at 33 is missing',
        'after the jump: pitch 36 at 32.5 is not in the piece',
      ]);
  });
});

test.describe('the state', () => {
  const state = () => ({
    plays: 'piece',
    pieceStart: { bar: 5, ppq: 16, repeat: true },
    piece: { label: 'groove-spec-piece', passages: [{ name: 'verse' }, { name: 'turn' }] },
    tempo: 120,
  });

  test('the piece, its settings and the choice are kept to be compared', () => {
    expect(pieceParts(state())).toEqual({
      plays: 'piece', pieceStart: state().pieceStart, piece: state().piece });
  });

  test('a session that has not loaded and set the piece cannot be saved as if it had', () => {
    expect(() => requirePiece(state())).not.toThrow();
    for (const wrong of [
      { plays: 'scenes' },
      { piece: null },
      { pieceStart: { bar: 1, ppq: 0, repeat: true } },
      { pieceStart: { bar: 1, ppq: 16, repeat: true } },
      { pieceStart: { bar: 5, ppq: 16, repeat: false } },
    ])
      expect(() => requirePiece({ ...state(), ...wrong })).toThrow(PieceContractError);
  });
});
