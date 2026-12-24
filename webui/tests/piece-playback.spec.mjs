// The preview plays a piece beside its scenes (groove-spec-v2 M003/S01, rows GV14, GV16,
// GV17, GV19, GV21 and GV22). What the engine plays is held to renderPiece() in
// tests/wasm_api_spec_tests.cpp; these check that the page gives it to the engine that is
// heard, and that the sound follows.
import { readFileSync } from 'node:fs';
import { createRequire } from 'node:module';

import { test, expect } from '@playwright/test';

import { startServer, openWasmHost, applyPresetByName, play, installProbes, renderSignature } from './wasm-playback-helpers.mjs';
import { README, README_PIECE } from './spec-documents.mjs';

const require = createRequire(import.meta.url);
const Ajv = require('ajv');
const schema = require('../bridge.schema.json');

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

// Two entries, of 4 and 2 quarter notes.
const twoParts = JSON.stringify({
  schemaVersion: 2,
  ensemble: { lanes: { bell: { pulse: '1/8' }, kick: { pulse: '1/16' } } },
  passages: {
    Verse: { meter: '4/4', statements: [{ play: { lane: 'bell', pattern: { euclid: [3, 8] } } }] },
    Break: { statements: [{ play: { lane: 'kick', pattern: { euclid: [4, 4] } } }] },
  },
  arrangement: [{ passage: 'Verse', bars: 1 }, { passage: 'Break', pulses: 8, of: 'kick' }],
});

const pieceState = (page) => page.evaluate(() => {
  const { piece: held, plays, pieceStart } = window.PolyHost.getState();
  return JSON.parse(JSON.stringify({ piece: held, plays, pieceStart }));
});
const act = (page, name, payload = {}) =>
  page.evaluate(([n, p]) => window.PolyHost.action(n, p), [name, payload]);

// The next frame with the song held at this quarter note.
const frameAt = (page, quarters) => page.evaluate((at) => new Promise((resolve) => {
  window.__polyHoldClock8 = at * 2;
  let done = false;
  window.PolyHost.onFrame((frame) => {
    if (done || frame.t8 !== at * 2) return;
    done = true;
    resolve(JSON.parse(JSON.stringify(frame)));
  });
}), quarters);

test('the page is told what the piece holds and where it is', async ({ page }) => {
  const ajv = new Ajv({ allErrors: true });
  ajv.addSchema(schema, 'bridge');
  const holds = (name, value) => {
    const check = ajv.getSchema(`bridge#/definitions/${name}`);
    expect(check(value), JSON.stringify(check.errors)).toBe(true);
  };
  await open(page);
  expect(await pieceState(page)).toEqual({ piece: null, plays: 'scenes', pieceStart: { bar: 1, ppq: 0, repeat: false } });
  await act(page, 'choosePiece');
  expect((await pieceState(page)).plays).toBe('scenes'); // there is none to choose
  expect((await frameAt(page, 1)).piece).toBeUndefined();

  await send(page, 'loadSpec', twoParts);
  const shown = await pieceState(page);
  holds('piece', shown.piece);
  expect(shown.plays).toBe('piece');
  expect(shown.piece.label).toBe('my-piece');
  expect(shown.piece.laneNames).toEqual(['bell', 'kick']);
  expect(shown.piece.passages.map((p) => [p.name, p.barPpq, p.lanes.map((l) => l.lane)])).toEqual(
    [['Verse', 4, [0]], ['Break', 0, [1]]]);
  expect(shown.piece.entries).toEqual([{ passage: 0, lengthPpq: 4 }, { passage: 1, lengthPpq: 2 }]);

  const verse = await frameAt(page, 3.75);
  holds('frame', verse);
  expect(verse.piece).toEqual({ where: 'playing', entry: 0, pass: 0, ppq: 3.75 });
  expect((await frameAt(page, 4)).piece).toEqual({ where: 'playing', entry: 1, pass: 0, ppq: 0 });
  expect((await frameAt(page, 6)).piece.where).toBe('ended');
  await act(page, 'setPieceStart', { bar: 3 });
  expect((await frameAt(page, 6)).piece.where).toBe('before');
  expect((await frameAt(page, 13)).piece).toEqual({ where: 'playing', entry: 1, pass: 0, ppq: 1 });
  expect((await pieceState(page)).pieceStart).toEqual({ bar: 3, ppq: 8, repeat: false });

  await act(page, 'selectScene', { scene: 'B' });
  expect(await pieceState(page)).toMatchObject({ plays: 'scenes', piece: { label: 'my-piece' } });
  expect((await frameAt(page, 14)).piece).toBeUndefined();
  await send(page, 'undoSpec');
  expect((await pieceState(page)).piece).toBe(null);
});

test('start, repeat and the choice are heard while the piece plays', async ({ page }) => {
  await open(page);
  await send(page, 'loadSpec', twoParts);
  await play(page);
  const starts = async () => (await bar(page)).map((note) => note.start);
  expect(await starts()).toEqual([0, 1.5, 3]);
  const later = (from) => page.evaluate((at) => {
    const M = window.__polyModule;
    const copy = M._poly_create();
    M._poly_copy_piece(copy, window.__polyPlaybackCtx);
    const count = M._poly_render(copy, at, at + 4, 120, 44100, 512, 1, 0, 0, 0, 1);
    M._poly_destroy(copy);
    return count;
  }, from);
  expect(await later(8)).toBe(0); // it has ended
  await act(page, 'setPieceRepeat', { on: true });
  expect(await later(8)).toBeGreaterThan(0);
  await act(page, 'setPieceStart', { bar: 2 });
  expect(await starts()).toEqual([]);
  expect(await later(4)).toBe(3);
  expect((await pieceState(page)).pieceStart).toEqual({ bar: 2, ppq: 4, repeat: true });
  for (const [asked, given] of [[0, 1], [100000, 9999], [Number.NaN, 1], [2.9, 2]]) {
    await act(page, 'setPieceStart', { bar: asked });
    expect((await pieceState(page)).pieceStart.bar).toBe(given);
  }
  await act(page, 'selectScene', { scene: 'A' });
  expect((await bar(page)).length).toBeGreaterThan(3);
  await act(page, 'choosePiece');
  await act(page, 'setPieceStart', { bar: 1 });
  expect(await starts()).toEqual([0, 1.5, 3]);
});

const MANIFEST = readFileSync(new URL('../../site/public/samples/manifest.json', import.meta.url), 'utf8');

test('a piece\'s lanes sound as a groove\'s of the same names do', async ({ page }) => {
  await page.route('**/samples/manifest.json', (route) => route.fulfill({ contentType: 'application/json', body: MANIFEST }));
  await open(page);
  const roles = () => page.evaluate((samples) => {
    const files = window.__polyAudioProbe.sampleFilesByNote;
    return Object.fromEntries(Object.entries(files).map(([note, file]) => [note, samples.find((s) => s.file === file).role]));
  }, JSON.parse(MANIFEST).samples);
  await send(page, 'loadSpec', README_PIECE);
  await expect.poll(roles).toEqual({ 36: 'kick', 42: 'hat' });
  await act(page, 'selectScene', { scene: 'A' });
  await expect.poll(async () => Object.keys(await roles()).length).toBeGreaterThan(2);
  await act(page, 'choosePiece');
  await expect.poll(roles).toEqual({ 36: 'kick', 42: 'hat' });
});
