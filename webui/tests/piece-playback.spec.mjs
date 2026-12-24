// The preview plays a piece beside its scenes (groove-spec-v2 M003/S01, rows GV14, GV16,
// GV17 and GV19). What the engine plays is held to renderPiece() in
// tests/wasm_api_spec_tests.cpp; these check that the page gives it to the engine that is
// heard, and that the sound follows.
import { test, expect } from '@playwright/test';

import { startServer, openWasmHost, applyPresetByName, play, installProbes, renderSignature } from './wasm-playback-helpers.mjs';
import { README } from './spec-documents.mjs';

let server;
let baseUrl;

test.beforeAll(async () => {
  ({ server, baseUrl } = await startServer());
});

test.afterAll(() => {
  if (server && !server.killed) server.kill('SIGTERM');
});

// `lanes` lanes that all play `hits` hits in 16 sixteenths.
const piece = (hits, lanes = 1) => {
  const names = Array.from({ length: lanes }, (_, i) => `drum${i}`);
  return JSON.stringify({
    schemaVersion: 2,
    ensemble: { lanes: Object.fromEntries(names.map((name) => [name, { pulse: '1/16' }])) },
    passages: { Verse: { statements: names.map((lane) => ({ play: { lane, pattern: { euclid: [hits, 16] } } })) } },
    arrangement: [{ passage: 'Verse', pulses: 1600, of: names[0] }],
  });
};

async function open(page) {
  await openWasmHost(page, baseUrl);
  await applyPresetByName(page, 'Deep House');
  await installProbes(page);
}

const send = (page, name, text) =>
  page.evaluate(([n, t]) => {
    let detail;
    window.addEventListener('polySpecResult', (e) => { detail = e.detail; }, { once: true });
    window.PolyHost.action(n, t === undefined ? {} : { name: 'my-piece.json', bytes: Array.from(new TextEncoder().encode(t)) });
    return detail;
  }, [name, text]);

// The notes of the first bar of the engine that is heard or edited, from a copy.
const bar = (page, which = 'playback') =>
  page.evaluate((w) => {
    const M = window.__polyModule;
    const from = w === 'playback' ? window.__polyPlaybackCtx : window.__polyEngineCtx;
    const copy = M._poly_create();
    M._poly_copy_scenes(copy, from);
    M._poly_copy_piece(copy, from);
    const count = M._poly_render(copy, 0, 4, 120, 44100, 512, 1, 0, 0, 0, 1);
    const at = M._poly_event_buffer(copy) >> 3;
    const notes = Array.from({ length: count }, (_, i) => ({
      start: M.HEAPF64[at + i * 6], length: M.HEAPF64[at + i * 6 + 3], lane: M.HEAPF64[at + i * 6 + 5] }));
    M._poly_destroy(copy);
    return notes;
  }, which);

const names = (page) => page.evaluate(() => window.PolyHost.getState().lanes.map((lane) => lane.name));

test('a piece is heard as soon as it is loaded, and going back restores what played', async ({ page }) => {
  await open(page);
  await play(page);
  const scenes = await bar(page);
  const labels = await names(page);

  const loaded = await send(page, 'loadSpec', piece(5));
  expect(loaded).toMatchObject({ ok: true, action: 'load', name: 'my-piece.json', scene: '', laneNames: ['drum0'] });
  const five = await bar(page);
  expect(five).toHaveLength(5);
  for (const note of five) expect(note.length).toBeGreaterThan(0); // every note has an end
  expect(await names(page)).toEqual(labels);

  expect((await send(page, 'loadSpec', piece(3))).ok).toBe(true);
  expect(await bar(page)).toHaveLength(3);
  expect(await send(page, 'undoSpec')).toMatchObject({ ok: true, action: 'undo', scene: '' });
  expect(await bar(page)).toEqual(five);
  expect((await send(page, 'undoSpec')).ok).toBe(false);

  // A groove is heard in place of the piece, and going back brings the piece back.
  expect((await send(page, 'loadSpec', README)).ok).toBe(true);
  expect((await bar(page)).some((note) => note.lane === 2)).toBe(true);
  expect((await send(page, 'undoSpec')).ok).toBe(true);
  expect(await bar(page)).toEqual(five);
  await page.evaluate(() => window.__polyModule._poly_choose_piece(window.__polyPlaybackCtx, 0));
  expect(await bar(page)).toEqual(scenes);
});

test('going back from the first piece leaves the scenes as they were', async ({ page }) => {
  await open(page);
  await play(page);
  const before = await bar(page);
  const sound = await renderSignature(page, 'playback');
  await send(page, 'loadSpec', piece(5));
  expect(await renderSignature(page, 'playback')).toBe(sound); // the scenes beneath it
  expect((await send(page, 'undoSpec')).ok).toBe(true);
  expect(await bar(page)).toEqual(before);
});

test('a piece loaded before Play is what Play plays', async ({ page }) => {
  await open(page);
  await send(page, 'loadSpec', piece(7));
  await play(page);
  expect(await bar(page)).toHaveLength(7);
  expect(await bar(page)).toEqual(await bar(page, 'engine'));
});

test('every lane of a piece sounds, more of them than the scene has', async ({ page }) => {
  await open(page);
  await send(page, 'loadSpec', README); // three lanes
  await send(page, 'loadSpec', piece(16, 8));
  await play(page);
  // Eight lanes at eight hits a second: far more sounds than three of them could make.
  await page.waitForFunction(() => window.__polyAudioProbe.playing, null, { timeout: 15000 });
  const counts = () => page.evaluate(() => {
    const probe = window.__polyAudioProbe;
    return { sounds: probe.nodesStarted, missing: probe.missingNotes };
  });
  await expect.poll(async () => (await counts()).sounds, { timeout: 15000 }).toBeGreaterThan(64);
  expect((await counts()).missing).toEqual([]);
});
