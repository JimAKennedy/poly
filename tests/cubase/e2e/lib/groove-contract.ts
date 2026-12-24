import path from 'node:path';

import { REPO_ROOT } from './cdp';
import { mutationActive } from './preset-contract';
import type { ProbeNote } from './probe-assert';

// groove-spec M003/S02 (PS25) — a groove spec loaded in Cubase plays the same hits and
// accents after the project is saved and reopened.
//
// WHAT IS EXPECTED is written out below from groove-spec's own README, which lists the hits
// and accents its last example has. It is not read back from Poly, so a load that went wrong
// cannot supply its own answer.

/** The README's groove: the file the guide shows, given to the page as a person would. */
export const EXAMPLE = path.join(REPO_ROOT, 'site', 'public', 'examples', 'groove-spec.json');
export const EXAMPLE_LABEL = 'groove-spec';

/** File the save pass writes and the reopen pass reads, in the session dir. */
export const EXPECTED_FILE = 'groove-expected.json';

export const BARS = 4;
const PULSES_PER_BAR = 16;
const PPQ_PER_PULSE = 0.25;
const PPQ_TOLERANCE = 5e-4;
/** Between Poly's plain hit (64 of 127) and its strongest accent (110). */
const ACCENTED_ABOVE = (64 + 110) / 2 / 127;

/** One bar, in sixteenth-note pulses. The pitches are Poly's for these lane names. */
const ONE_BAR = [
  { lane: 'kick', pitch: 36, hits: [0, 4, 8, 12], accents: [0] },
  { lane: 'snare', pitch: 38, hits: [4, 12], accents: [] as number[] },
  { lane: 'hat', pitch: 42, hits: [1, 2, 3, 5, 6, 7, 9, 10, 11, 13, 14, 15], accents: [2, 6, 10, 14] },
];

export interface Hit {
  pulse: number;
  pitch: number;
  accented: boolean;
}

const byPlace = (a: Hit, b: Hit) => a.pulse - b.pulse || a.pitch - b.pitch;

/** Every hit of the passage. */
export function expectedHits(): Hit[] {
  const all: Hit[] = [];
  for (let bar = 0; bar < BARS; bar++)
    for (const { pitch, hits, accents } of ONE_BAR)
      for (const hit of hits)
        all.push({ pulse: bar * PULSES_PER_BAR + hit, pitch, accented: accents.includes(hit) });
  return all.sort(byPlace);
}

export class GrooveContractError extends Error {}

/**
 * What is wrong with the notes captured, one line each; empty when they are the groove.
 * The transport runs on a little past the passage, so later notes are left out. A capture
 * that stops short is reported as the hits it lacks.
 */
export function hitFindings(expected: Hit[], notes: ProbeNote[]): string[] {
  if (notes.length === 0) throw new GrooveContractError('the probe captured no notes');
  const found: string[] = [];
  const key = (h: Hit) => `${h.pulse}/${h.pitch}`;
  const heard = new Map<string, Hit>();
  for (const note of notes) {
    if (note.ppq >= BARS * PULSES_PER_BAR * PPQ_PER_PULSE - PPQ_TOLERANCE) continue;
    const pulse = Math.round(note.ppq / PPQ_PER_PULSE);
    const hit = { pulse, pitch: note.pitch, accented: note.velocity > ACCENTED_ABOVE };
    if (Math.abs(note.ppq - pulse * PPQ_PER_PULSE) > PPQ_TOLERANCE)
      found.push(`pitch ${note.pitch} at ppq ${note.ppq} is on no pulse`);
    else if (heard.has(key(hit))) found.push(`pitch ${note.pitch} at pulse ${pulse} sounds twice`);
    else heard.set(key(hit), hit);
  }
  for (const want of expected) {
    const got = heard.get(key(want));
    if (!got) found.push(`pitch ${want.pitch} at pulse ${want.pulse} is missing`);
    else if (got.accented !== want.accented)
      found.push(`pitch ${want.pitch} at pulse ${want.pulse} is ${got.accented ? '' : 'not '}accented`);
    heard.delete(key(want));
  }
  for (const extra of heard.values()) found.push(`pitch ${extra.pitch} at pulse ${extra.pulse} is not in the groove`);
  return found;
}

/** The parts of a `state` push that a load sets. */
export function savedParts(state: object): Record<string, unknown> {
  const { preset, seed, macros, lanes } = state as Record<string, unknown>;
  return { preset, seed, macros, lanes };
}

/** Every value that differs, by its path. */
export function stateFindings(expected: unknown, actual: unknown, at = 'state'): string[] {
  const isObject = (v: unknown): v is Record<string, unknown> => typeof v === 'object' && v !== null;
  if (!isObject(expected) || !isObject(actual))
    return Object.is(expected, actual) ? [] : [`${at}: ${JSON.stringify(expected)} -> ${JSON.stringify(actual)}`];
  const keys = [...new Set([...Object.keys(expected), ...Object.keys(actual)])];
  return keys.flatMap((k) => stateFindings(expected[k], actual[k], `${at}.${k}`));
}

/** The state about to be saved must be the loaded groove, or reopening it proves nothing. */
export function requireLoaded(state: object): void {
  const { preset, lanes } = state as { preset: string; lanes: Array<{ name: string }> };
  const names = lanes.map((l) => l.name).join(', ');
  if (preset !== EXAMPLE_LABEL || names !== 'kick, snare, hat')
    throw new GrooveContractError(`the state is '${preset}' with lanes ${names}, not the example`);
}

/**
 * The red path: POLY_E2E_MUTATE=ps25-move-hit. The kick on the second beat of the first bar
 * is EXPECTED a pulse later than it is written, so the comparison must fail on it. Nothing
 * Poly does is changed.
 */
export function applyMutation(expected: Hit[], mutate: string | undefined): Hit[] {
  if (!mutationActive('ps25-move-hit', mutate)) return expected;
  return expected.map((h) => (h.pulse === 4 && h.pitch === 36 ? { ...h, pulse: 5 } : h));
}
