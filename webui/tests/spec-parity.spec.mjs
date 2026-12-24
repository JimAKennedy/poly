// The preview and the plugin give one document the same result (groove-spec M003/S01,
// row PS24). tests/host/groove_spec_host_tests.cpp holds the plugin to the same file of
// expected results.
import { readFileSync } from 'node:fs';
import { test, expect } from '@playwright/test';

import { startServer, openWasmHost } from './wasm-playback-helpers.mjs';

const fixture = (name) => JSON.parse(readFileSync(new URL(`../../tests/fixtures/${name}`, import.meta.url), 'utf8'));
const { documents } = fixture('groove-spec-set.json');
const expected = fixture('groove-spec-set.expected.json');

let server;
let baseUrl;

test.beforeAll(async () => {
  ({ server, baseUrl } = await startServer());
});

test.afterAll(() => {
  if (server && !server.killed) server.kill('SIGTERM');
});

// Every value the plugin sends for `wanted`, as the preview has it. The plugin writes
// four decimal places, so numbers match to within half of the last one.
function differences(wanted, found, path = '') {
  if (typeof wanted === 'number' && typeof found === 'number')
    return Math.abs(wanted - found) <= 0.00005 ? [] : [`${path}: ${found}, not ${wanted}`];
  if (wanted === null || typeof wanted !== 'object' || found === null || typeof found !== 'object')
    return wanted === found ? [] : [`${path}: ${JSON.stringify(found)}, not ${JSON.stringify(wanted)}`];
  if (Array.isArray(wanted) && wanted.length !== found.length)
    return [`${path}: ${found.length} items, not ${wanted.length}`];
  return Object.keys(wanted).flatMap((key) => differences(wanted[key], found[key], `${path}/${key}`));
}

// What the piece plays in its first 48 quarter notes, as the plugin's test writes it.
const firstNotes = (page) => page.evaluate(() => {
  const M = window.__polyModule;
  return Array.from({ length: 12 }, (_, bar) => {
    const notes = [];
    for (let at = bar * 4; at < bar * 4 + 4; at++) {
      const count = M._poly_render(window.__polyEngineCtx, at, at + 1, 120, 44100, 512, 1, 0, 0, 0, 0);
      const first = M._poly_event_buffer(window.__polyEngineCtx) >> 3;
      for (let i = 0; i < count; i++) {
        const [start, pitch, velocity] = M.HEAPF64.subarray(first + i * 6, first + i * 6 + 3);
        notes.push([Math.round(start * 1e4) / 1e4, pitch, Math.round(velocity * 127)]);
      }
    }
    return notes.sort((a, b) => a[0] - b[0] || a[1] - b[1]).map((note) => note.join(':')).join(' ');
  });
});

test('the comparison notices one changed step', () => {
  const { state } = expected.readme;
  const changed = structuredClone(state);
  changed.lanes[0].pattern[4] = 0;
  expect(differences(state, structuredClone(state))).toEqual([]);
  expect(differences(state, changed)).toEqual(['/lanes/0/pattern/4: 0, not 1']);
});

test('the preview gives every document of the shared set the expected result', async ({ page }) => {
  await openWasmHost(page, baseUrl);
  expect(documents.map((d) => d.name)).toEqual(Object.keys(expected));
  for (const { name, text, padTo } of documents) {
    const { result, state } = await page.evaluate(([document, size]) => {
      window.PolyHost.action('applyPreset', { index: 0 });
      let detail;
      window.addEventListener('polySpecResult', (e) => { detail = e.detail; }, { once: true });
      window.PolyHost.action('loadSpec', {
        bytes: Array.from(new TextEncoder().encode(document.padEnd(size || 0, ' '))), name: 'my-groove.json',
      });
      return { result: detail, state: JSON.parse(JSON.stringify(window.PolyHost.getState())) };
    }, [text, padTo]);
    const wanted = expected[name];
    expect(result.ok, name).toBe(wanted.ok);
    if (!wanted.ok) {
      expect(result.refusals, name).toEqual(wanted.refusals);
      continue;
    }
    expect(result.notices, name).toEqual(wanted.notices);
    if (wanted.piece) {
      expect(result.laneNames, name).toEqual(wanted.piece.laneNames);
      expect(JSON.parse(JSON.stringify(state.piece)), name).toEqual(wanted.piece);
      expect(await firstNotes(page), name).toEqual(wanted.notes);
      continue;
    }
    expect(differences(wanted.state, state), name).toEqual([]);
  }
});
