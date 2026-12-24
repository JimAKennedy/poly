// A person loads a groove spec and reads what happened (groove-spec M002/S02, rows
// PS21 to PS23). The engine's side is in spec-engine.spec.mjs.
import { readFileSync } from 'node:fs';
import { test, expect } from '@playwright/test';

import { startServer, openWasmHost, applyPresetByName, play, installProbes, renderSignature } from './wasm-playback-helpers.mjs';
import { pageUrl, bootEmbedded, pushEmbeddedState } from './test-helpers.mjs';
import { README, README_HITS, SIEVE_77, oneLane, drop, midiLoop } from './spec-documents.mjs';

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
    if (velocity > (64 + 110) / 2 / 127) lanes[laneNames[lane]].accented.push(ppq * 4);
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

});

// The native side is played by the test: it hears what the page sends, and answers as
// web_ui_view.cpp does.
test.describe('groove-spec M003/S01 — in the plugin', () => {
  const open = async (page) => {
    await bootEmbedded(page);
    await page.evaluate(() => {
      window.__sent = [];
      window.polyHostCall = (json) => window.__sent.push(JSON.parse(json));
    });
    await pushEmbeddedState(page);
    await expect(page.locator('.strip')).not.toHaveCount(0);
  };
  const sent = (page, name) =>
    page.evaluate((n) => window.__sent.filter((m) => m.type === 'action' && m.name === n), name);
  const answer = (page, result) =>
    page.evaluate((r) => window.polyHostPush(JSON.stringify({ type: 'specResult', result: r })), {
      ok: true, action: 'load', name: 'groove.json', scene: 'A', laneNames: ['kick'], notices: [], refusals: [], ...result,
    });

  test('a chosen file and a dropped one are sent whole', async ({ page }) => {
    await open(page);
    const [chooser] = await Promise.all([page.waitForEvent('filechooser'), page.locator('#loadBtn').click()]);
    await chooser.setFiles({ name: 'chosen.json', mimeType: 'application/json', buffer: Buffer.from(README) });
    await expect.poll(async () => (await sent(page, 'loadSpec')).length).toBe(1);
    await drop(page, '#chrome', SIEVE_77, 'dropped.json');
    await expect.poll(async () => (await sent(page, 'loadSpec')).length).toBe(2);
    const messages = await sent(page, 'loadSpec');
    expect(messages.map((m) => m.payload.name)).toEqual(['chosen.json', 'dropped.json']);
    expect(messages.map((m) => Buffer.from(m.payload.bytes).toString())).toEqual([README, SIEVE_77]);
  });

  test('a MIDI file dropped on a lane is still an import', async ({ page }) => {
    await open(page);
    await drop(page, '.strip[data-lane="1"]', midiLoop(), 'loop.mid');
    await expect.poll(async () => (await sent(page, 'fitMidi')).length).toBe(1);
    expect(await sent(page, 'loadSpec')).toEqual([]);
  });

  test('the answer is shown, and Go back is sent', async ({ page }) => {
    await open(page);
    await answer(page, { ok: false, name: 'bad "one".json', scene: '', refusals: [
      { kind: 'malformed', reason: 'a <b>name</b>', lane: '', line: 2, column: 7 }] });
    await expect(panel(page)).toContainText('bad "one".json was not loaded');
    await expect(lines(page)).toHaveText(['Line 2, column 7: a <b>name</b>']);
    await expect(undo(page)).toBeHidden();
    await answer(page, { scene: 'B', notices: ['A name was cut.'] });
    await expect(panel(page)).toContainText('Loaded groove.json into scene B');
    await expect(lines(page)).toHaveText(['A name was cut.']);
    await undo(page).click();
    expect(await sent(page, 'undoSpec')).toHaveLength(1);
    await answer(page, { action: 'undo', name: '', scene: 'B' });
    await expect(panel(page)).toContainText('Scene B is back as it was');
    await expect(undo(page)).toBeHidden();
  });

  // The editor's window is 1160 by 760 pixels.
  test('the header keeps to one line in the editor\'s window', async ({ page }) => {
    await page.setViewportSize({ width: 1160, height: 760 });
    await open(page);
    const tops = await page.locator('#chrome button:visible').evaluateAll((all) =>
      all.map((b) => { const r = b.getBoundingClientRect(); return Math.round((r.top + r.bottom) / 2); }));
    expect(Math.max(...tops) - Math.min(...tops)).toBeLessThan(6);
    const load = await page.locator('#loadBtn').boundingBox();
    expect(load.x + load.width).toBeLessThanOrEqual(1160);
  });
});

const panel = (page) => page.locator('#specPanel');
const lines = (page) => page.locator('#specPanel .spec-lines li');
const undo = (page) => page.locator('#specPanel .spec-undo');

test.describe('groove-spec M002/S02 — reading what happened', () => {
  test('a load says so, and a refusal says why and changes nothing', async ({ page }) => {
    await open(page);
    await expect(panel(page)).toBeHidden();
    const before = await renderSignature(page, 'engine');
    await drop(page, '#chrome', SIEVE_77, 'sieve.json');
    await expect(panel(page)).toContainText('sieve.json was not loaded. Nothing has changed.');
    await expect(lines(page)).toHaveCount(1);
    await expect(lines(page)).toContainText(/Lane 'sieve' .*77.*64/);
    await expect(undo(page)).toBeHidden();
    expect(await renderSignature(page, 'engine')).toBe(before);

    await drop(page, '#chrome', README, 'readme.json');
    await expect(panel(page)).toContainText('Loaded readme.json into scene A.');
    await expect(lines(page)).toHaveCount(0);
    await expect(undo(page)).toBeVisible();
  });

  test('a file that is not JSON gives its line and column', async ({ page }) => {
    await open(page);
    await drop(page, '#chrome', '{"schemaVersion": 1,\n  oops}', 'broken.json');
    await expect(lines(page)).toHaveText([/^Line 2, column 3: /]);
  });

  test('every reason is listed, and one with no words for its lane names it', async ({ page }) => {
    await open(page);
    const two = JSON.parse(README);
    two.ensemble.lanes.kick.pulse = '1/12';
    two.ensemble.lanes.hat.pulse = '1/3';
    await drop(page, '#chrome', JSON.stringify(two), 'two.json');
    await expect(lines(page)).toHaveCount(2);
    await expect(lines(page).nth(0)).toContainText(/kick.*1\/12/);
    await expect(lines(page).nth(1)).toContainText(/hat.*1\/3/);
    await page.evaluate(() => window.dispatchEvent(new CustomEvent('polySpecResult', { detail: {
      ok: false, action: 'load', name: 'x.json', scene: '', laneNames: [], notices: [],
      refusals: [{ kind: 'too-much-work', reason: 'this takes too much work', lane: 'bell', line: 0, column: 0 }],
    } })));
    await expect(lines(page)).toHaveText(["Lane 'bell': this takes too much work"]);
  });

  test('a shortened name is mentioned', async ({ page }) => {
    await open(page);
    await drop(page, '#chrome', oneLane({ euclid: [3, 8] }, { lane: 'a-very-long-name' }), 'long.json');
    await waitForNames(page, ['a-very-long-nam']);
    await expect(lines(page)).toContainText(['a-very-long-name']);
  });

  test('text from a file is never markup', async ({ page }) => {
    const markup = '<img src=x onerror="window.__ran=1">';
    await open(page);
    const documents = [oneLane({ euclid: [3, 8] }, { lane: markup }), oneLane({ ref: markup }),
      oneLane({ ref: 'a' }, { patterns: { [markup]: { euclid: [1, 2] } } }), oneLane({ [markup]: 1 })];
    for (const text of documents) {
      await drop(page, '#chrome', text, `${markup}.json`);
      await expect(panel(page)).toContainText(`${markup}.json was not loaded`);
      await expect(lines(page)).not.toHaveCount(0);
      expect(await page.locator('#specPanel img').count()).toBe(0);
    }
    await drop(page, '#chrome', README, `${markup}.json`);
    await expect(page.locator('#presetName')).toHaveText(markup);
    await page.waitForTimeout(100);
    expect(await page.locator('#win img').count()).toBe(0);
    expect(await page.evaluate(() => window.__ran)).toBeUndefined();
  });

  test('Morph is refused in words', async ({ page }) => {
    await open(page);
    await page.locator('#scM').click();
    await drop(page, '#chrome', README, 'readme.json');
    await expect(lines(page)).toContainText(['Choose scene A or B first']);
  });

  test('a .mid dropped off a lane is told where to go', async ({ page }) => {
    await open(page);
    await drop(page, '#chrome', midiLoop(), 'loop.mid');
    await expect(panel(page)).toContainText('loop.mid is a MIDI file. Drop it on a lane.');
  });

  test('a long list scrolls and stays inside the window', async ({ page }) => {
    await open(page);
    const lanes = {};
    const statements = [];
    for (let i = 0; i < 60; i++) {
      lanes[`lane${i}`] = { pulse: '1/12' };
      statements.push({ play: { lane: `lane${i}`, pattern: { euclid: [1, 4] } } });
    }
    await drop(page, '#chrome', JSON.stringify({ schemaVersion: 1, ensemble: { lanes }, statements }), 'many.json');
    await expect.poll(() => lines(page).count()).toBeGreaterThan(50);
    const [win, box] = [await page.locator('#win').boundingBox(), await panel(page).boundingBox()];
    expect(box.y + box.height).toBeLessThan(win.y + win.height);
    await expect(page.locator('#specPanel .spec-close')).toBeInViewport();
  });
});

test.describe('groove-spec M002/S02 — going back', () => {
  const load = async (page) => {
    await drop(page, '#chrome', README, 'readme.json');
    await waitForNames(page, ['kick', 'snare', 'hat']);
  };

  for (const key of ['Enter', 'Space', 'mouse']) {
    test(`Go back works with ${key}`, async ({ page }) => {
      await open(page);
      await page.evaluate(() => window.PolyHost.action('setLaneName', { lane: 0, name: 'Mine' }));
      const [before, sound] = [await names(page), await renderSignature(page, 'engine')];
      await load(page);
      await page.evaluate(() => window.PolyHost.action('setFixedStep', { lane: 0, step: 1, on: true }));
      if (key === 'mouse') await undo(page).click();
      else {
        await undo(page).focus();
        await page.keyboard.press(key);
      }
      await waitForNames(page, before);
      expect(await renderSignature(page, 'engine')).toBe(sound);
      await expect(page.locator('#presetName')).toHaveText('Deep House');
      await expect(undo(page)).toBeHidden();
      await expect(panel(page)).toContainText('Scene A is back as it was.');
      if (key !== 'mouse') await expect(page.locator('#specPanel .spec-close')).toBeFocused();
      expect(await page.evaluate(() => window.__polyAudioProbe.playing)).toBe(false);
    });
  }

  test('a load ends the question about a .mid on a lane that is gone', async ({ page }) => {
    await open(page);
    await drop(page, '.strip[data-lane="1"]', midiLoop(), 'loop.mid');
    await expect(page.locator('.import-confirm')).toHaveCount(1);
    await drop(page, '#chrome', '{', 'broken.json');
    await expect(panel(page)).toBeVisible();
    await expect(page.locator('.import-confirm')).toHaveCount(1);
    await load(page);
    await expect(panel(page)).toContainText('Loaded');
    await expect(page.locator('.import-confirm')).toHaveCount(0);
  });

  test('a refused file leaves the offer standing', async ({ page }) => {
    await open(page);
    const before = await names(page);
    await load(page);
    await drop(page, '#chrome', '{', 'broken.json');
    await expect(panel(page)).toContainText('broken.json was not loaded');
    await undo(page).click();
    await waitForNames(page, before);
  });

  test('Close and Escape end the offer, and give the focus back', async ({ page }) => {
    await open(page);
    for (const how of ['Close', 'Escape']) {
      await load(page);
      await undo(page).focus();
      if (how === 'Close') await page.locator('#specPanel .spec-close').click();
      else await page.keyboard.press('Escape');
      await expect(panel(page)).toBeHidden();
      await expect(page.locator('#loadBtn')).toBeFocused();
      await drop(page, '#chrome', '{', 'broken.json');
      await expect(panel(page)).toBeVisible();
      await expect(undo(page)).toBeHidden();
    }
  });

  test('a preset ends the offer in its own scene only', async ({ page }) => {
    await open(page);
    const choose = async () => {
      await page.locator('#presetName').click();
      await page.locator('#presetMenu [data-index="3"]').click();
    };
    await load(page);
    await page.locator('#scB').click();
    await choose();
    await expect(undo(page)).toBeVisible();
    await page.locator('#scA').click();
    await choose();
    await expect(panel(page)).toBeHidden();
  });
});

// PS23
test('groove-spec M002/S02 — a step switched on in a loaded lane is heard while playing', async ({ page }) => {
  await open(page);
  await drop(page, '#chrome', README, 'readme.json');
  await waitForNames(page, ['kick', 'snare', 'hat']);
  await page.locator('#specPanel .spec-close').click();
  await play(page);
  expect((await hits(page, 'playback')).snare.onsets).toEqual([4, 12]);

  await page.getByRole('button', { name: 'snare step 7' }).click();
  // The snare repeats every 8 pulses, so its seventh step sounds on 6 and 14.
  const edited = { ...README_HITS, snare: { onsets: [4, 6, 12, 14], accented: [] } };
  for (const engine of ['engine', 'playback']) expect(await hits(page, engine)).toEqual(edited);
});

test.describe('groove-spec-v2 M001/S02 — accent strengths', () => {
  // Four accents on pulses 0 to 3, strongest first, over a hit on every pulse.
  const FOUR = JSON.stringify({
    schemaVersion: 2,
    ensemble: { lanes: { bell: { pulse: '1/16' } } },
    statements: [{ play: { lane: 'bell', pattern: { euclid: [16, 16] },
      accent: [0, 1, 2, 3].map((p) => ({ fixed: [p], steps: 16 })) } }],
  });
  const accents = (page) => page.evaluate(() => window.PolyHost.getState().lanes[0].accents.slice(0, 5));
  const levels = (page) => page.locator('[data-acc]').evaluateAll((all) => all.slice(0, 5).map((b) => b.dataset.level));
  const toggleLane = (page) => page.click('.strip[data-lane="0"] .ex');

  test('loaded strengths are shown, kept, and the ones a click gives', async ({ page }) => {
    await open(page);
    await drop(page, '#chrome', FOUR, 'four.json');
    await waitForNames(page, ['bell']);
    const loaded = await accents(page);
    await page.locator('#specPanel .spec-close').click(); // it lies over the lane's button
    await toggleLane(page);
    expect(await levels(page)).toEqual(['1', '2', '3', '4', '0']);
    await toggleLane(page);
    await toggleLane(page);
    await play(page);
    await page.waitForTimeout(300);
    expect(await accents(page)).toEqual(loaded);

    // Pulse 4 is plain. Four clicks take it through the strengths the engine loaded.
    for (let i = 0; i < 4; i++) {
      await page.locator('[data-acc="4"]').click();
      expect((await accents(page))[4]).toBeCloseTo(loaded[i], 4);
    }
    expect((await accents(page)).slice(0, 4)).toEqual(loaded.slice(0, 4));
  });
});
