// The committed WebAssembly engine loads a groove spec (groove-spec M002/S01, rows
// PS17, PS18 and PS20). These run the wasm-host's actions; the controls a person uses
// are in spec-load.spec.mjs.
import { test, expect } from '@playwright/test';

import {
  startServer,
  openWasmHost,
  applyPresetByName,
  play,
  installProbes,
  laneConfig,
  renderSignature,
} from './wasm-playback-helpers.mjs';
import { README, README_HITS, SIEVE_77, chainOf, heavyArrangement, heavyGroove, longName, pieceAtTheLimits, zeros } from './spec-documents.mjs';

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
  await applyPresetByName(page, 'Deep House');
  await installProbes(page);
}

// Send an action and return what the host reports about it.
const send = (page, name, payload) =>
  page.evaluate(
    ([n, p]) =>
      new Promise((resolve, reject) => {
        const timer = setTimeout(() => reject(new Error(`no polySpecResult after ${n}`)), 5000);
        window.addEventListener('polySpecResult', (e) => { clearTimeout(timer); resolve(e.detail); }, { once: true });
        if (p.text !== undefined) p = { name: p.name, bytes: Array.from(new TextEncoder().encode(p.text)) };
        window.PolyHost.action(n, p);
      }),
    [name, payload],
  );
const load = (page, text, name = 'my-groove.json') => send(page, 'loadSpec', { text, name });

const shown = (page) =>
  page.evaluate(() => {
    const s = window.PolyHost.getState();
    return { preset: s.preset, scene: s.scene, seed: s.seed, macros: s.macros, chain: s.chain,
      lanes: s.lanes.map(({ emissions, _emHead, _emCount, ...lane }) => lane) };
  }).then((s) => JSON.parse(JSON.stringify(s)));

test.describe('groove-spec M002/S01 — the engine survives any document', () => {
  test('one at the work limit, on either side of it', async ({ page }) => {
    await open(page);
    const before = await renderSignature(page, 'engine');
    expect((await load(page, chainOf(128))).refusals.map((r) => r.kind)).toEqual(['too-much-work']);
    expect((await load(page, chainOf(127))).ok).toBe(true);
    await applyPresetByName(page, 'Deep House');
    expect(await renderSignature(page, 'engine')).toBe(before);
  });

  test('the largest file it reads, and larger ones', async ({ page }) => {
    await open(page);
    const before = await renderSignature(page, 'engine');
    expect((await load(page, zeros(65536))).refusals.map((r) => r.kind)).toEqual(['invalid-argument']);
    for (const bytes of [65537, 4 * 1024 * 1024]) {
      const result = await load(page, zeros(bytes));
      expect(result.refusals).toHaveLength(1);
      expect(result.refusals[0].kind).toBe('too-large');
      expect(result.refusals[0].reason).toContain('64 KB');
    }
    expect(await renderSignature(page, 'engine')).toBe(before);
    expect((await load(page, README)).ok).toBe(true);
  });
});

test.describe('groove-spec-v2 M002/S01 — many long lanes', () => {
  for (const [what, document] of [
    ['three passages', heavyArrangement(3, 8)],
    ['eight passages', heavyArrangement(8, 8)],
    ['one groove of 24 lanes', heavyGroove(24)],
  ]) {
    test(`${what} are refused, and the engine plays on`, async ({ page }) => {
      await open(page);
      const before = await renderSignature(page, 'engine');
      expect((await load(page, document)).refusals.map((r) => r.kind)).toEqual(['too-much-work']);
      expect(await renderSignature(page, 'engine')).toBe(before);
      expect((await load(page, README)).ok).toBe(true);
    });
  }
});

// No page loads a piece yet, so these call the engine itself.
test.describe('groove-spec-v2 M002/S01 — a piece in the engine', () => {
  // Loads a piece into the page's engine, and gives the kinds of its refusals.
  const loadPiece = (page, text) =>
    page.evaluate((document) => {
      const M = window.__polyModule;
      const ctx = window.__polyEngineCtx;
      const bytes = new TextEncoder().encode(document);
      const at = M._malloc(bytes.length);
      M.HEAPU8.set(bytes, at);
      const ok = M._poly_load_piece(ctx, at, bytes.length) === 1;
      M._free(at);
      const refusals = Array.from({ length: M._poly_spec_refusal_count(ctx) }, (_, i) =>
        M.UTF8ToString(M._poly_spec_refusal_kind(ctx, i)));
      return { ok, refusals };
    }, text);

  test('one at every limit loads, again and again, and the engine plays on', async ({ page }) => {
    await open(page);
    const before = await renderSignature(page, 'engine');
    const piece = pieceAtTheLimits();
    expect(piece).toHaveLength(65536);
    for (let i = 0; i < 5; i++) expect(await loadPiece(page, piece)).toEqual({ ok: true, refusals: [] });
    expect(await renderSignature(page, 'engine')).toBe(before);
    // A person who loads it is told that Poly plays no arrangement.
    const { ok, refusals } = await load(page, piece);
    expect(ok).toBe(false);
    expect(refusals.map((r) => r.kind)).toEqual(['missing-capability']);
    expect(refusals[0].reason).toContain('arrangement');
    expect((await load(page, README)).ok).toBe(true);
  });

  test('one that is too much work is refused', async ({ page }) => {
    await open(page);
    const before = await renderSignature(page, 'engine');
    expect((await loadPiece(page, pieceAtTheLimits())).ok).toBe(true);
    for (const document of [heavyArrangement(3, 8), heavyArrangement(8, 8), heavyArrangement(60, 8)])
      expect(await loadPiece(page, document)).toEqual({ ok: false, refusals: ['too-much-work'] });
    expect(await renderSignature(page, 'engine')).toBe(before);
  });
});

test.describe('groove-spec M003/S03 — long names', () => {
  // groove-spec allows 128 characters. Before it had a limit, 32 KB of this stopped
  // the engine for good.
  test('a longer name is one refusal, and the engine plays on', async ({ page }) => {
    await open(page);
    const before = await renderSignature(page, 'engine');
    for (const document of [longName(16000, 1000), longName(30000, 2000)]) {
      const { ok, refusals } = await load(page, document);
      expect(ok).toBe(false);
      expect(refusals.map((r) => r.kind)).toEqual(['malformed']);
      expect(refusals[0].line).toBe(1);
      expect(refusals[0].column).toBeGreaterThan(0);
    }
    // The longest name allowed, as often as 64 KB holds it.
    expect((await load(page, longName(128, 3900))).refusals).toHaveLength(3900);
    expect(await renderSignature(page, 'engine')).toBe(before);
    expect((await load(page, README)).ok).toBe(true);
  });
});

test.describe('groove-spec M002/S01 — loading and going back', () => {
  test('a load names its lanes, and going back restores the names, labels and groove', async ({ page }) => {
    await open(page);
    await page.evaluate(() => window.PolyHost.action('setLaneName', { lane: 1, name: 'My clap' }));
    await page.evaluate(() => window.PolyHost.edit('lane.0.velocity', 0.2, 'perform'));
    const before = await shown(page);

    const result = await load(page, README);
    expect(result).toMatchObject({ ok: true, action: 'load', name: 'my-groove.json', scene: 'A', notices: [], refusals: [] });
    const loaded = await shown(page);
    expect(loaded.preset).toBe('my-groove');
    expect(loaded.lanes.map((l) => l.name)).toEqual(['kick', 'snare', 'hat']);
    for (const lane of loaded.lanes) {
      // The README gives 16 pulses; a lane that repeats sooner is shown once.
      expect(16 % lane.steps, lane.name).toBe(0);
      const onsets = Array.from({ length: 16 }, (_, i) => i).filter((i) => lane.pattern[i % lane.steps]);
      expect(onsets, lane.name).toEqual(README_HITS[lane.name].onsets);
    }

    expect(await send(page, 'undoSpec', {})).toMatchObject({ ok: true, action: 'undo', scene: 'A' });
    expect(await shown(page)).toEqual(before);
    expect((await send(page, 'undoSpec', {})).ok).toBe(false);
    expect(await shown(page)).toEqual(before);
  });

  test('going back works from the other scene', async ({ page }) => {
    await open(page);
    const before = await shown(page);
    await load(page, README);
    await page.evaluate(() => window.PolyHost.action('selectScene', { scene: 'B' }));
    const inB = await shown(page);
    expect(await send(page, 'undoSpec', {})).toMatchObject({ ok: true, scene: 'A' });
    expect(await shown(page)).toEqual(inB);
    await page.evaluate(() => window.PolyHost.action('selectScene', { scene: 'A' }));
    expect(await shown(page)).toEqual(before);
  });

  test('a refused document changes nothing, playing or not', async ({ page }) => {
    await open(page);
    await play(page);
    const before = await shown(page);
    const sound = await renderSignature(page, 'playback');
    for (const text of ['{', SIEVE_77, '']) {
      const result = await load(page, text);
      expect(result.ok).toBe(false);
      expect(result.refusals.length).toBeGreaterThan(0);
      expect(await shown(page)).toEqual(before);
      expect(await renderSignature(page, 'playback')).toBe(sound);
    }
    expect(await page.evaluate(() => window.PolyHost.getState() && window.__polyAudioProbe.playing)).toBe(true);
  });

  test('a load and going back are heard while playing', async ({ page }) => {
    await open(page);
    await play(page);
    const before = await renderSignature(page, 'playback');
    await load(page, README);
    for (const lane of [0, 1, 2]) expect(await laneConfig(page, 'playback', lane)).toBe(await laneConfig(page, 'engine', lane));
    expect(await renderSignature(page, 'playback')).not.toBe(before);
    await send(page, 'undoSpec', {});
    expect(await renderSignature(page, 'playback')).toBe(before);
  });

  test('a load reaches its scene while the chain plays the other', async ({ page }) => {
    await open(page);
    await page.evaluate(() => {
      window.PolyHost.action('chainAddEntry', {});
      window.PolyHost.edit('chain.entry.0.scene', 0.5, 'end');
      window.PolyHost.edit('chain.enabled', 1, 'end');
    });
    await play(page);
    await page.waitForFunction(() => window.__polyModule._poly_scene_select(window.__polyPlaybackCtx) === 1);
    // Scene `scene` of the playing engine, read from a copy.
    const sceneOf = (scene) =>
      page.evaluate((s) => {
        const M = window.__polyModule;
        const copy = M._poly_create();
        M._poly_copy_scenes(copy, window.__polyPlaybackCtx);
        M._poly_action_select_scene(copy, s);
        const lanes = [0, 1, 2].map((l) => window.__m006.laneConfig(copy, l));
        M._poly_destroy(copy);
        return lanes;
      }, scene);
    const b = await sceneOf(1);
    await load(page, README);
    expect(await sceneOf(0)).toEqual([0, 1, 2].map(() => expect.any(String)));
    for (const lane of [0, 1, 2]) expect((await sceneOf(0))[lane]).toBe(await laneConfig(page, 'engine', lane));
    expect(await sceneOf(1)).toEqual(b);
  });
});
