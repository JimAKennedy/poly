import { readFileSync, statSync, writeFileSync } from 'node:fs';
import path from 'node:path';

import { test, expect } from '@playwright/test';

import { connect, playScenario, polyEditor, readSettledProbe, remote, requestState, sessionDir } from './lib/cdp';
import { stateFindings } from './lib/groove-contract';
import {
  BARS,
  BARS_AFTER_JUMP,
  EXAMPLE,
  EXPECTED_FILE,
  START_BAR,
  applyMutation,
  expectedHits,
  passFindings,
  pieceParts,
  requirePiece,
} from './lib/piece-contract';
import { noteOns, parseProbeJsonl } from './lib/probe-assert';

// groove-spec-v2 M003/S04 (GV28) — a piece loaded in Poly's own window is saved with the Cubase
// project, and plays the same when the project is opened again: from the start of the song, and
// after a jump into its second passage.
//
// Two passes, selected by POLY_SESSION_MODE, as groove-spec.spec.ts has:
//
//   save    -- load the guide's piece, set its start to bar 5 and Repeat on, record the native
//              state, and have Cubase save.
//   reopen  -- in a fresh Cubase on that saved copy: the state must be the one recorded. Then the
//              song plays past the piece's end, jumps to the right locator while it plays, and
//              goes on. The notes must be those the document asks for (lib/piece-contract.ts).
//
// POLY_E2E_MUTATE=gv28-move-hit expects one hit an eighth note late, so the reopen pass must
// fail on that hit.

const SAVE_CONFIRM_TIMEOUT_MS = 20_000;

const sleep = (ms: number) => new Promise((r) => setTimeout(r, ms));

test.describe('L4: a piece is saved with the project, and plays from its middle (GV28)', () => {
  test.skip(
    !['save', 'reopen'].includes(process.env.POLY_SESSION_MODE ?? ''),
    'POLY_SESSION_MODE must be save or reopen',
  );

  test('save: the piece loads through the editor, is set, and the project is saved', async () => {
    test.skip(process.env.POLY_SESSION_MODE !== 'save');
    const cpr = process.env.POLY_SESSION_CPR;
    if (!cpr) throw new Error('POLY_SESSION_CPR is not set -- start this session with start-session.ps1');

    const browser = await connect();
    try {
      const page = await polyEditor(browser);
      await page.locator('#specFile').setInputFiles(EXAMPLE);
      await expect(page.locator('#specPanel')).toContainText('Loaded groove-spec-piece.json as a piece');
      await expect(page.locator('#piece')).toBeVisible();
      await page.locator('#piece .pc-start').fill(String(START_BAR));
      await page.locator('#piece .pc-start').press('Enter');
      await page.locator('#piece .pc-repeat').click();
      await expect(page.locator('#piece .pc-repeat')).toHaveAttribute('aria-pressed', 'true');
      const state = await requestState(page);
      requirePiece(state);
      writeFileSync(path.join(sessionDir(), EXPECTED_FILE), JSON.stringify(pieceParts(state), null, 2));
    } finally {
      await browser.close().catch(() => {});
    }

    const before = statSync(cpr).mtimeMs;
    remote('save');
    const deadline = Date.now() + SAVE_CONFIRM_TIMEOUT_MS;
    while (statSync(cpr).mtimeMs === before && Date.now() < deadline) await sleep(500);
    expect(
      statSync(cpr).mtimeMs,
      `${cpr} was not rewritten within ${SAVE_CONFIRM_TIMEOUT_MS}ms of File > Save`,
    ).not.toBe(before);
  });

  test('reopen: the piece is the one saved, and plays the same from its start and its middle', async () => {
    test.skip(process.env.POLY_SESSION_MODE !== 'reopen');
    const saved = JSON.parse(readFileSync(path.join(sessionDir(), EXPECTED_FILE), 'utf-8'));

    const browser = await connect();
    try {
      const page = await polyEditor(browser);
      await expect(page.locator('#piece')).toBeVisible();
      const state = await requestState(page);
      const changed = stateFindings(saved, pieceParts(state));
      expect(changed, `the reopened piece differs from the one saved:\n  ${changed.join('\n  ')}`).toEqual([]);
    } finally {
      await browser.close().catch(() => {});
    }

    playScenario('--bars', String(BARS), '--tempo', '120', '--then-from-right', String(BARS_AFTER_JUMP));
    const probe = path.join(sessionDir(), 'probe.jsonl');
    const notes = noteOns(parseProbeJsonl(await readSettledProbe(probe), probe));
    const wrong = passFindings(applyMutation(expectedHits(), process.env.POLY_E2E_MUTATE), notes);
    expect(wrong, `the notes are not the piece:\n  ${wrong.join('\n  ')}`).toEqual([]);
  });
});
