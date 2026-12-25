import path from 'node:path';

import { REPO_ROOT } from './cdp';
import { mutationActive } from './preset-contract';
import type { ProbeNote } from './probe-assert';
import { splitPasses, type Pass } from './transport-contract';

// groove-spec-v2 M003/S04 (GV28) — a piece loaded in Cubase plays the same after the project is
// saved and reopened, from its start and from its middle.
//
// WHAT IS EXPECTED is worked out below by hand from the document, and is not read back from
// Poly, so a load that went wrong cannot supply its own answer.

/** The guide's piece, given to the page as a person would. */
export const EXAMPLE = path.join(REPO_ROOT, 'site', 'public', 'examples', 'groove-spec-piece.json');
export const EXAMPLE_LABEL = 'groove-spec-piece';

/** File the save pass writes and the reopen pass reads, in the session dir. */
export const EXPECTED_FILE = 'piece-expected.json';

/** Bars of 4/4 played from the start of the song: past the piece's end, so that it repeats. */
export const BARS = 14;
/** Bars played after the jump to the right locator. */
export const BARS_AFTER_JUMP = 2;
/** The bar the piece starts at. */
export const START_BAR = 5;

const QUARTERS_PER_BAR = 4;
const PIECE_START = (START_BAR - 1) * QUARTERS_PER_BAR;
/** The fixture's right locator, bar 9: eight quarter notes into `turn`, inside its third bar. */
const JUMP_TO = 32;
const PPQ_TOLERANCE = 5e-4;
const EIGHTH = 0.5;

const KICK = 36;
const SNARE = 38;
const HAT = 42;
/** Poly's velocities: a plain hit, and the two strongest accents. A lane with one accent has
 *  the strongest. */
const PLAIN = 64;
const FIRST = 110;
const SECOND = 90;

/** One bar of a passage: [eighth note in the bar, pitch, velocity]. */
type Bar = { eighths: number; hits: Array<[number, number, number]> };

const VERSE: Bar = {
  eighths: 8,
  hits: [
    [0, KICK, FIRST], [4, KICK, PLAIN],
    [2, SNARE, PLAIN], [6, SNARE, PLAIN],
    [0, HAT, FIRST], [1, HAT, PLAIN], [2, HAT, SECOND], [3, HAT, PLAIN],
    [4, HAT, SECOND], [5, HAT, PLAIN], [6, HAT, SECOND], [7, HAT, PLAIN],
  ],
};
/** 7/8, counted 2+2+3. */
const TURN: Bar = {
  eighths: 7,
  hits: [
    [0, KICK, FIRST], [3, KICK, PLAIN],
    [4, SNARE, PLAIN],
    [0, HAT, FIRST], [1, HAT, PLAIN], [2, HAT, SECOND], [3, HAT, PLAIN],
    [4, HAT, SECOND], [5, HAT, PLAIN], [6, HAT, PLAIN],
  ],
};
/** The whole piece, bar by bar: 2 of verse, 4 of turn, 2 of verse. */
const PIECE = [VERSE, VERSE, TURN, TURN, TURN, TURN, VERSE, VERSE];

export interface Hit {
  ppq: number;
  pitch: number;
  velocity: number;
}

export class PieceContractError extends Error {}

const byPlace = (a: Hit, b: Hit) => a.ppq - b.ppq || a.pitch - b.pitch;

/** Every hit in the song to a little after the last bar played, repeating at the piece's end. */
export function expectedHits(): Hit[] {
  const hits: Hit[] = [];
  let at = PIECE_START;
  for (let bar = 0; at < (BARS + 1) * QUARTERS_PER_BAR; bar++) {
    const { eighths, hits: inBar } = PIECE[bar % PIECE.length];
    for (const [eighth, pitch, velocity] of inBar) hits.push({ ppq: at + eighth * EIGHTH, pitch, velocity });
    at += eighths * EIGHTH;
  }
  return hits.sort(byPlace);
}

/** The strength a velocity stands for. The host may round it by one on the way to the probe. */
function level(velocity: number): number {
  const midi = Math.round(velocity * 127);
  return [PLAIN, SECOND, FIRST].find((v) => Math.abs(v - midi) <= 1) ?? midi;
}

function differences(expected: Hit[], notes: ProbeNote[], from: number, to: number): string[] {
  const within = (ppq: number) => ppq >= from - PPQ_TOLERANCE && ppq < to - PPQ_TOLERANCE;
  const key = (h: { ppq: number; pitch: number }) => `${h.ppq}/${h.pitch}`;
  const found: string[] = [];
  const heard = new Map<string, Hit>();
  for (const note of notes) {
    if (!within(note.ppq)) continue;
    const ppq = Math.round(note.ppq / EIGHTH) * EIGHTH;
    const hit = { ppq, pitch: note.pitch, velocity: level(note.velocity) };
    if (Math.abs(note.ppq - ppq) > PPQ_TOLERANCE) found.push(`pitch ${note.pitch} at ${note.ppq} is on no eighth note`);
    else if (heard.has(key(hit))) found.push(`pitch ${hit.pitch} at ${ppq} sounds twice`);
    else heard.set(key(hit), hit);
  }
  for (const want of expected.filter((h) => within(h.ppq))) {
    const got = heard.get(key(want));
    if (!got) found.push(`pitch ${want.pitch} at ${want.ppq} is missing`);
    else if (got.velocity !== want.velocity)
      found.push(`pitch ${want.pitch} at ${want.ppq} has velocity ${got.velocity}, not ${want.velocity}`);
    heard.delete(key(want));
  }
  for (const extra of heard.values()) found.push(`pitch ${extra.pitch} at ${extra.ppq} is not in the piece`);
  return found;
}

/**
 * What is wrong with the notes captured, one line each; empty when they are the piece, both
 * from the start of the song and after the jump. A capture without the jump, or with a jump to
 * anywhere but the second passage, proves nothing about the middle and is an error.
 */
export function passFindings(expected: Hit[], notes: ProbeNote[]): string[] {
  const passes: Pass[] = splitPasses(notes);
  if (passes.length !== 2)
    throw new PieceContractError(`the probe captured ${passes.length} pass(es) of the transport, not 2`);
  const [first, jumped] = passes;
  if (jumped.startPpq < JUMP_TO - PPQ_TOLERANCE || jumped.startPpq > JUMP_TO + 1)
    throw new PieceContractError(
      `the transport jumped to ${jumped.startPpq}, which is not inside the second passage at ${JUMP_TO}`);
  return [
    ...differences(expected, first.notes, 0, BARS * QUARTERS_PER_BAR).map((f) => `from the start: ${f}`),
    ...differences(expected, jumped.notes, JUMP_TO, JUMP_TO + BARS_AFTER_JUMP * QUARTERS_PER_BAR).map(
      (f) => `after the jump: ${f}`),
  ];
}

/** The parts of a `state` push that hold the piece. */
export function pieceParts(state: object): Record<string, unknown> {
  const { plays, pieceStart, piece } = state as Record<string, unknown>;
  return { plays, pieceStart, piece };
}

/** The state about to be saved must be the piece as it was set, or reopening it proves nothing. */
export function requirePiece(state: object): void {
  const { plays, pieceStart, piece } = state as {
    plays: string;
    pieceStart: { bar: number; ppq: number; repeat: boolean };
    piece: { label: string } | null;
  };
  if (plays !== 'piece' || piece?.label !== EXAMPLE_LABEL)
    throw new PieceContractError(`Poly plays the ${plays}, and its piece is '${piece?.label}', not the example`);
  if (pieceStart.bar !== START_BAR || pieceStart.ppq !== PIECE_START || !pieceStart.repeat)
    throw new PieceContractError(`the piece's start is ${JSON.stringify(pieceStart)}, not bar ${START_BAR} with Repeat`);
}

/**
 * The red path: POLY_E2E_MUTATE=gv28-move-hit. One kick of the second passage is EXPECTED an
 * eighth note later than it is written, so both passes must fail on it. Nothing Poly does is
 * changed.
 */
export function applyMutation(expected: Hit[], mutate: string | undefined): Hit[] {
  if (!mutationActive('gv28-move-hit', mutate)) return expected;
  return expected.map((h) => (h.ppq === 32.5 && h.pitch === KICK ? { ...h, ppq: 33 } : h));
}
