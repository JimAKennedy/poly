// A person loads a groove spec and reads what happened (groove-spec M002/S02, rows
// PS21 to PS23). The engine's side is in spec-engine.spec.mjs.
import { readFileSync } from 'node:fs';
import { test, expect } from '@playwright/test';

import { startServer, openWasmHost, applyPresetByName, play, installProbes, renderSignature } from './wasm-playback-helpers.mjs';
import { pageUrl } from './test-helpers.mjs';
import { README, README_HITS, drop, midiLoop } from './spec-documents.mjs';

const MANIFEST = readFileSync(new URL('../../site/public/samples/manifest.json', import.meta.url), 'utf8');

let server;
let baseUrl;

test.beforeAll(async () => {
  ({ server, baseUrl } = await startServer());
});

test.afterAll(() => {
  if (server && !server.killed) server.kill('SIGTERM');
});

async function open(page) {
  await openWasmHost(page, baseUrl);
  await expect(page.locator('.strip')).not.toHaveCount(0);
  await applyPresetByName(page, 'Deep House');
  await installProbes(page);
}

const names = (page) => page.evaluate(() => window.PolyHost.getState().lanes.map((l) => l.name));
const waitForNames = (page, expected) => expect.poll(() => names(page)).toEqual(expected);

// What the engine plays in one bar: each lane's pulses, and the louder ones.
async function hits(page, which = 'engine') {
  const laneNames = await names(page);
  const lanes = Object.fromEntries(laneNames.map((n) => [n, { onsets: [], accented: [] }]));
  const notes = (await renderSignature(page, which)).split(' ').map((n) => n.split(':').map(Number));
  for (const [ppq, , velocity, lane] of notes) {
    if (ppq >= 4) continue;
    lanes[laneNames[lane]].onsets.push(ppq * 4);
    if (velocity > (80 + 108) / 2 / 127) lanes[laneNames[lane]].accented.push(ppq * 4);
  }
  for (const lane of Object.values(lanes)) lane.onsets.sort((a, b) => a - b);
  return lanes;
}

test.describe('groove-spec M002/S02 — loading a file', () => {
  for (const [where, target] of [['the header', '#chrome'], ['a lane', '.strip[data-lane="1"]'], ['the page outside the window', 'body']]) {
    test(`the README's groove dropped on ${where} plays`, async ({ page }) => {
      await open(page);
      await page.evaluate(() => {
        window.__loads = 0;
        window.addEventListener('polySpecResult', () => window.__loads++);
      });
      await drop(page, target, README, 'readme.json');
      await waitForNames(page, ['kick', 'snare', 'hat']);
      await page.waitForTimeout(100);
      expect(await page.evaluate(() => window.__loads), 'a second load would make going back return to the first').toBe(1);
      await expect(page.locator('.strip')).toHaveCount(3);
      expect(await hits(page)).toEqual(README_HITS);
      await expect(page.locator('#presetName')).toHaveText('readme');
      await play(page);
      expect(await hits(page, 'playback')).toEqual(README_HITS);
    });
  }

  test('a file can be chosen by keyboard, twice in a row', async ({ page }) => {
    await open(page);
    for (const key of ['Enter', 'Space']) {
      await applyPresetByName(page, 'Deep House');
      await page.locator('#loadBtn').focus();
      const [chooser] = await Promise.all([page.waitForEvent('filechooser'), page.keyboard.press(key)]);
      await chooser.setFiles({ name: 'readme.json', mimeType: 'application/json', buffer: Buffer.from(README) });
      await waitForNames(page, ['kick', 'snare', 'hat']);
    }
    expect(await hits(page)).toEqual(README_HITS);
    expect(await page.evaluate(() => window.__polyAudioProbe.playing), 'Space on the button also pressed Play').toBe(false);
  });

  test('its lanes get a kick, a snare and a hat sample', async ({ page }) => {
    await page.route('**/samples/manifest.json', (route) => route.fulfill({ contentType: 'application/json', body: MANIFEST }));
    await open(page);
    await drop(page, '#chrome', README, 'readme.json');
    await waitForNames(page, ['kick', 'snare', 'hat']);
    const roleOf = (file) => JSON.parse(MANIFEST).samples.find((s) => s.file === file)?.role;
    await expect.poll(async () => {
      const files = await page.evaluate(() =>
        window.PolyHost.getState().lanes.map((l) => window.__polyAudioProbe.sampleFilesByNote[l.note]));
      return files.map(roleOf);
    }).toEqual(['kick', 'snare', 'hat']);
  });

  test('a .mid on a lane still fits that lane, and elsewhere changes nothing', async ({ page }) => {
    await open(page);
    // Fitting keeps a lane's own swing and probability, so start from lanes with neither.
    await page.evaluate(() => window.PolyHost.action('applyPreset', { index: 0 }));
    const before = await names(page);
    // The eighths on which lane 1 sounds in the first bar.
    const lane1 = async () =>
      (await renderSignature(page, 'engine')).split(' ').map((n) => n.split(':').map(Number))
        .filter(([ppq, , , lane]) => lane === 1 && ppq < 4).map(([ppq]) => ppq * 2);
    const old = await lane1();
    for (const name of ['loop.mid', 'no-ending']) {
      await drop(page, '#chrome', midiLoop(), name);
      await page.waitForTimeout(150);
      expect(await lane1()).toEqual(old);
    }
    await drop(page, '.strip[data-lane="1"]', midiLoop(), 'no-ending');
    await expect(page.locator('.import-confirm[data-lane="1"]')).toBeVisible();
    expect(await lane1()).toEqual([0, 2, 4, 5, 7]);
    expect(await names(page)).toEqual(before);
  });

  test('the header keeps to one line and nothing overlaps', async ({ page }) => {
    await page.setViewportSize({ width: 1200, height: 800 });
    await open(page);
    const boxes = await page.evaluate(() =>
      [...document.querySelectorAll('#chrome > *, #chrome .right > *')]
        .filter((el) => el.offsetWidth && !el.classList.contains('right') && getComputedStyle(el).position !== 'absolute')
        .map((el) => el.getBoundingClientRect()).map((r) => [r.left, r.right]).sort((a, b) => a[0] - b[0]));
    for (let i = 1; i < boxes.length; i++) expect(boxes[i][0]).toBeGreaterThanOrEqual(boxes[i - 1][1] - 0.5);
  });

  test('without Poly\'s engine the button says why it is off', async ({ page }) => {
    await page.goto(pageUrl);
    await expect(page.locator('#loadBtn')).toHaveAttribute('aria-disabled', 'true');
    await expect(page.locator('#loadBtn')).toHaveAttribute('title', /engine/);
  });

  test('the plugin shows no button until it can load', async ({ page }) => {
    await page.addInitScript(() => { window.__POLY_EMBEDDED__ = true; });
    await page.goto(pageUrl);
    await expect(page.locator('#loadBtn')).toBeHidden();
  });
});
