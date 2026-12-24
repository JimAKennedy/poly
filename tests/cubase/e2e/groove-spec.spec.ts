import { readFileSync, statSync, writeFileSync } from 'node:fs';
import path from 'node:path';

import { test, expect } from '@playwright/test';

import { connect, playScenario, polyEditor, readSettledProbe, remote, requestState, sessionDir } from './lib/cdp';
import {
  BARS,
  EXAMPLE,
  EXPECTED_FILE,
  applyMutation,
  expectedHits,
  hitFindings,
  requireLoaded,
  savedParts,
  stateFindings,
} from './lib/groove-contract';
import { noteOns, parseProbeJsonl } from './lib/probe-assert';

// groove-spec M003/S02 (PS25) — a groove spec loaded in Poly's own window is saved with the
// Cubase project, and plays the same hits and accents when the project is opened again.
//
// Two passes, selected by POLY_SESSION_MODE, as session-recall.spec.ts does and on a scratch
// copy of the fixture for the same reason:
//
//   save    -- give the page's own file input the example the guide shows, wait for the panel
//              to say it loaded, record the native state, and have Cubase save.
//   reopen  -- in a fresh Cubase on that saved copy: the state must be the one recorded, and
//              four bars through poly_midi_probe must be the hits groove-spec's README lists.
//
// This is also the only automatic check of the page and the native side together. On macOS
// each is tested against the message between them.
//
// POLY_E2E_MUTATE=ps25-move-hit expects one hit a pulse late (lib/groove-contract.ts), so the
// reopen pass must fail on that hit.

const SAVE_CONFIRM_TIMEOUT_MS = 20_000;

const sleep = (ms: number) => new Promise((r) => setTimeout(r, ms));

test.describe('L4: a groove spec is saved with the project (PS25)', () => {
  test.skip(
    !['save', 'reopen'].includes(process.env.POLY_SESSION_MODE ?? ''),
    'POLY_SESSION_MODE must be save or reopen',
  );

  test('save: the example loads through the editor and the project is saved', async () => {
    test.skip(process.env.POLY_SESSION_MODE !== 'save');
    const cpr = process.env.POLY_SESSION_CPR;
    if (!cpr) throw new Error('POLY_SESSION_CPR is not set -- start this session with start-session.ps1');

    const browser = await connect();
    try {
      const page = await polyEditor(browser);
      await expect(page.locator('#loadBtn')).toBeVisible();
      await page.locator('#specFile').setInputFiles(EXAMPLE);
      await expect(page.locator('#specPanel')).toContainText('Loaded groove-spec.json into scene');
      const state = await requestState(page);
      requireLoaded(state);
      writeFileSync(path.join(sessionDir(), EXPECTED_FILE), JSON.stringify(savedParts(state), null, 2));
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

  test('reopen: the groove is the one saved, and plays the same hits and accents', async () => {
    test.skip(process.env.POLY_SESSION_MODE !== 'reopen');
    const saved = JSON.parse(readFileSync(path.join(sessionDir(), EXPECTED_FILE), 'utf-8'));

    const browser = await connect();
    try {
      const state = await requestState(await polyEditor(browser));
      const changed = stateFindings(saved, savedParts(state));
      expect(changed, `the reopened groove differs from the one saved:\n  ${changed.join('\n  ')}`).toEqual([]);
    } finally {
      await browser.close().catch(() => {});
    }

    playScenario('--bars', String(BARS), '--tempo', '120');
    const probe = path.join(sessionDir(), 'probe.jsonl');
    const notes = noteOns(parseProbeJsonl(await readSettledProbe(probe), probe));
    const wrong = hitFindings(applyMutation(expectedHits(), process.env.POLY_E2E_MUTATE), notes);
    expect(wrong, `the notes are not the groove:\n  ${wrong.join('\n  ')}`).toEqual([]);
  });
});
