// A person loads a piece and follows it (groove-spec-v2 M003/S02, rows GV21 and GV22). What
// the host tells the page is in piece-playback.spec.mjs.
import { test, expect } from '@playwright/test';

import { startServer, openWasmHost, applyPresetByName, play } from './wasm-playback-helpers.mjs';
import { bootEmbedded } from './test-helpers.mjs';
import { README, README_PIECE, drop, midiLoop, pieceAtTheLimits } from './spec-documents.mjs';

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
}

const load = async (page, text = README_PIECE, name = 'readme.json') => {
  await drop(page, '#chrome', text, name);
  await expect(page.locator('#piece')).toBeVisible();
};
// Holds the song at this quarter note.
const songAt = (page, quarters) => page.evaluate((at) => { window.__polyHoldClock8 = at * 2; }, quarters);
const entries = (page) => page.locator('#piece .pc-entry');
const nowEntry = (page) => page.locator('#piece .pc-entry').evaluateAll((all) => all.findIndex((e) => e.classList.contains('now')));
const status = (page) => page.locator('#piece .pc-status');
// Each lane shown: its name, its steps as a string (. for none, x for a hit, 1 to 4 for its
// accent), and the step that is lit.
const lanes = (page) => page.evaluate(() => [...document.querySelectorAll('#piece .pc-lane')].map((lane) => {
  const steps = [...lane.querySelectorAll('.pc-step')];
  return [
    lane.querySelector('.pc-name').textContent,
    steps.map((s) => (s.classList.contains('hit') ? (s.dataset.level === '0' ? 'x' : s.dataset.level) : '.')).join(''),
    steps.findIndex((s) => s.classList.contains('now')),
  ];
}));
// How many notes the engine that is heard has in a stretch of the song.
const notes = (page, from, to) => page.evaluate(([a, b]) => {
  const M = window.__polyModule;
  const copy = M._poly_create();
  M._poly_copy_piece(copy, window.__polyPlaybackCtx || window.__polyEngineCtx);
  let count = 0;
  for (let at = a; at < b; at++) count += M._poly_render(copy, at, at + 1, 120, 44100, 512, 1, 0, 0, 0, at === a ? 1 : 0);
  M._poly_destroy(copy);
  return count;
}, [from, to]);

const A = [['kick', 'x...x...x...x...'], ['hat', '1.x.x.x.2.x.x.x.']];

test('the README\'s piece is dropped, and shows its passages, order, lengths and lanes', async ({ page }) => {
  await open(page);
  await expect(page.locator('#pieceBtn')).toBeDisabled();
  await load(page);
  await expect(page.locator('#desk')).toBeHidden();
  await expect(page.locator('#pieceBtn')).toHaveClass(/\bon\b/);
  await expect(page.locator('#scA')).not.toHaveClass(/\bon\b/);
  await expect(page.locator('#piece .pc-title')).toHaveText('readme · 24 bars');
  expect(await entries(page).evaluateAll((all) => all.map((e) => [...e.children].slice(0, 2).map((c) => c.textContent)))).toEqual(
    [['A', '8 bars'], ['B', '12 bars'], ['A', '4 bars']]);
  const widths = await entries(page).evaluateAll((all) => all.map((e) => e.offsetWidth));
  expect(widths[0] / widths[2]).toBeCloseTo(2, 1);
  expect(widths[1] / widths[2]).toBeCloseTo(3, 1);
  expect((await lanes(page)).map(([name, steps]) => [name, steps])).toEqual(A);
  await expect(page.locator('#specPanel')).toContainText('Loaded readme.json as a piece');
  await expect(page.locator('#piece .pc-steps').nth(1)).toHaveAttribute('aria-label',
    'hat: hits on 1 (accent 1), 3, 5, 7, 9 (accent 2), 11, 13, 15, of 16 steps');
});

test('a piece is chosen as a file, and is heard', async ({ page }) => {
  await open(page);
  const [chooser] = await Promise.all([page.waitForEvent('filechooser'), page.locator('#loadBtn').click()]);
  await chooser.setFiles({ name: 'song.json', mimeType: 'application/json', buffer: Buffer.from(README_PIECE) });
  await expect(page.locator('#piece .pc-label')).toHaveText('song');
  await play(page);
  expect(await notes(page, 0, 4)).toBe(4 + 8);
  expect(await notes(page, 32, 36)).toBe(4);
  await expect.poll(() => page.evaluate(() => window.__polyAudioProbe.nodesStarted), { timeout: 15000 }).toBeGreaterThan(8);
  await expect(status(page)).toHaveText(/^Playing A, bar \d of 8$/);
});

test('the marked entry, its lanes and the lit steps follow the song across an edge', async ({ page }) => {
  await open(page);
  await load(page);
  await songAt(page, 31.8);
  await expect.poll(() => nowEntry(page)).toBe(0);
  await expect(status(page)).toHaveText('Stopped at A, bar 8 of 8');
  await expect.poll(() => lanes(page)).toEqual([[...A[0], 15], [...A[1], 15]]);
  await songAt(page, 32);
  await expect.poll(() => nowEntry(page)).toBe(1);
  await expect(status(page)).toHaveText('Stopped at B, bar 1 of 12');
  await expect(page.locator('#piece h2')).toHaveText('B entry 2 of 3 · 12 bars');
  expect(await lanes(page)).toEqual([['hat', '..x...x...x...x.', 0]]);
  await expect(entries(page).nth(1)).toHaveAttribute('aria-current', 'true');
  await songAt(page, 80.5);
  await expect.poll(() => nowEntry(page)).toBe(2);
  expect(await lanes(page)).toEqual([[...A[0], 2], [...A[1], 2]]);
  await songAt(page, 96);
  await expect(status(page)).toHaveText('The piece has ended');
  expect(await nowEntry(page)).toBe(-1);
  expect((await lanes(page)).map((lane) => lane[2])).toEqual([-1, -1]);
});

test('choosing an entry shows its passage until the song enters the next', async ({ page }) => {
  await open(page);
  await load(page);
  await songAt(page, 4);
  await expect.poll(() => nowEntry(page)).toBe(0);
  await entries(page).nth(1).click();
  expect(await lanes(page)).toEqual([['hat', '..x...x...x...x.', -1]]);
  await expect(entries(page).nth(1)).toHaveAttribute('aria-pressed', 'true');
  await songAt(page, 20); // still in the first
  await expect(status(page)).toHaveText('Stopped at A, bar 6 of 8');
  expect(await lanes(page)).toEqual([['hat', '..x...x...x...x.', -1]]);
  await songAt(page, 81);
  await expect.poll(async () => (await lanes(page))[0]).toEqual([...A[0], 4]);
  await expect(entries(page).nth(2)).toHaveAttribute('aria-pressed', 'true');
});

for (const by of ['mouse', 'keyboard']) {
  test(`start and repeat are set by ${by}, shown and heard`, async ({ page }) => {
    await open(page);
    await load(page);
    await play(page);
    const start = page.locator('#piece .pc-start');
    const repeat = page.locator('#piece .pc-repeat');
    if (by === 'mouse') {
      const box = await start.boundingBox();
      await page.mouse.move(box.x + box.width / 2, box.y + box.height / 2);
      await start.click({ clickCount: 3 });
      await page.keyboard.type('3');
      await page.locator('#piece h2').click(); // away from the box
      await repeat.click();
    } else {
      await start.focus();
      await page.keyboard.press('ArrowUp');
      await page.keyboard.press('ArrowUp');
      await page.keyboard.press('Tab');
      await expect(repeat).toBeFocused();
      await page.keyboard.press('Space');
    }
    await expect(repeat).toHaveAttribute('aria-pressed', 'true');
    await expect(start).toHaveValue('3');
    expect(await page.evaluate(() => window.__polyAudioProbe.playing), 'Space must not stop the song').toBe(true);
    expect(await notes(page, 0, 8)).toBe(0);
    expect(await notes(page, 8, 12)).toBe(12);
    expect(await notes(page, 8 + 96, 12 + 96)).toBe(12);
    await songAt(page, 7);
    await expect(status(page)).toHaveText('Starts at bar 3');
    await songAt(page, 8 + 96 + 33);
    await expect(status(page)).toHaveText('Playing B, bar 1 of 12, time 2 through');
    await repeat.click();
    await expect(repeat).toHaveAttribute('aria-pressed', 'false');
    await expect(status(page)).toHaveText('The piece has ended');
  });
}

test('a bar that is no number is put back, and one past the end is brought in', async ({ page }) => {
  await open(page);
  await load(page);
  const start = page.locator('#piece .pc-start');
  await start.fill('5');
  await start.press('Enter');
  await expect(start).toHaveValue('5');
  await start.fill('');
  await start.press('Tab');
  await expect(start).toHaveValue('5');
  await start.fill('0');
  await start.press('Enter');
  await expect(start).toHaveValue('1');
  await start.fill('123456');
  await start.press('Enter');
  await expect(start).toHaveValue('9999');
});

test('nothing offered beside a piece would edit a passage or change only scenes', async ({ page }) => {
  await open(page);
  await load(page);
  await page.locator('.spec-close').click();
  const reached = new Set();
  await page.evaluate(() => document.activeElement.blur());
  for (let i = 0; i < 40; i++) {
    await page.keyboard.press('Tab');
    reached.add(await page.evaluate(() => {
      const el = document.activeElement;
      return el === document.body ? 'body' : el.id || el.className.replace(/ (now|on)\b/g, '');
    }));
  }
  reached.delete('body');
  reached.delete('pc-entries'); // a strip that scrolls can have the focus itself
  reached.delete('pc-lanes');
  expect([...reached].sort()).toEqual(['armBtn', 'capBars', 'chip', 'chip pc-repeat', 'loadBtn', 'noteMapBtn', 'pc-entry', 'pc-start',
    'pieceBtn', 'play', 'scA', 'scB', 'scM'].sort());
  // The two plain chips copy the passage to a scene, and leave the piece alone.
  expect(await page.locator('#piece .chip:not(.pc-repeat)').allTextContents()).toEqual(['Copy to A', 'Copy to B']);
  for (const id of ['#presetName', '#seedDice', '#morphSlider', '#chainBtn', '#conv', '#desk'])
    await expect(page.locator(id)).toBeHidden();
  const before = await page.evaluate(() => JSON.stringify(window.PolyHost.getState()));
  await page.locator('#piece .pc-step').first().click();
  await page.locator('#piece .pc-step').first().dblclick();
  expect(await page.evaluate(() => JSON.stringify(window.PolyHost.getState()))).toBe(before);
});

test('a scene brings the lanes back, and Piece the piece', async ({ page }) => {
  await open(page);
  const before = await page.locator('.strip .nm b').allTextContents();
  await load(page);
  await page.locator('#scA').click();
  await expect(page.locator('#piece')).toBeHidden();
  await expect(page.locator('#scA')).toHaveClass(/\bon\b/);
  expect(await page.locator('.strip .nm b').allTextContents()).toEqual(before);
  await expect(page.locator('#chainBtn')).toBeVisible();
  await page.locator('#pieceBtn').focus();
  await page.keyboard.press('Enter');
  await expect(page.locator('#piece')).toBeVisible();
  await page.locator('#scM').click();
  await expect(page.locator('#morphSlider')).toBeVisible();
  await page.locator('#pieceBtn').click();
  await expect(page.locator('#morphSlider')).toBeHidden();
  await page.locator('.spec-undo').click();
  await expect(page.locator('#specPanel')).toContainText('What played before the file is back.');
  await expect(page.locator('#pieceBtn')).toBeDisabled();
  await expect(page.locator('#desk')).toBeVisible();
});

test('a MIDI file is refused beside a piece, and a groove replaces it', async ({ page }) => {
  await open(page);
  await load(page);
  await drop(page, '#piece', midiLoop(), 'loop.mid');
  await expect(page.locator('#specPanel')).toContainText('loop.mid is a MIDI file. A piece has no lanes to change.');
  await expect(page.locator('#piece')).toBeVisible();
  await drop(page, '#piece', README, 'groove.json');
  await expect(page.locator('#desk')).toBeVisible();
  expect(await page.locator('.strip .nm b').allTextContents()).toEqual(['kick', 'snare', 'hat']);
  await expect(page.locator('#pieceBtn')).toBeEnabled();
});

test('a file name is shown as text, and a passage may be silent', async ({ page }) => {
  await open(page);
  const markup = '<img src=x onerror=window.__ran=1>';
  await load(page, JSON.stringify({
    schemaVersion: 2,
    ensemble: { lanes: { bell: { pulse: '1/16' }, drum: { pulse: '1/8' } } },
    passages: {
      seven: { meter: { pulse: '1/8', groups: [2, 2, 3] }, statements: [
        { play: { lane: 'bell', pattern: { euclid: [5, 14] } } }, { play: { lane: 'drum', pattern: { euclid: [2, 5] } } }] },
      rest: { statements: [] },
    },
    arrangement: [{ passage: 'seven', pulses: 140, of: 'bell' }, { passage: 'rest', pulses: 6, of: 'bell' }],
  }), `${markup}.json`);
  await expect(page.locator('#piece .pc-label')).toHaveText(markup);
  await expect(page.locator('#specPanel')).toContainText(markup);
  await expect(page.locator('#piece .pc-length')).toHaveText('36.5 beats');
  expect(await entries(page).locator('span').allTextContents()).toEqual(['10 bars', '1.5 beats']);
  // Five eighths do not fit a bar of seven, so that lane is drawn once and turns on its own.
  await songAt(page, 3);
  await expect.poll(async () => (await lanes(page)).map(([name, steps, lit]) => [name, steps.length, lit])).toEqual(
    [['bell', 14, 12], ['drum', 5, 1]]);
  const [bell, drum] = await page.locator('#piece .pc-steps').evaluateAll((all) => all.map((e) => e.offsetWidth));
  expect(drum / bell).toBeCloseTo(5 / 7, 1);
  await entries(page).nth(1).click();
  await expect(page.locator('#piece .pc-silent')).toBeVisible();
  await songAt(page, 36);
  await expect(status(page)).toHaveText('Stopped at rest, beat 2 of 1.5');
  expect(await page.evaluate(() => window.__ran)).toBeUndefined();
});

// What the engine that is heard plays in the first four quarter notes: place, pitch, velocity.
const heardBar = (page) => page.evaluate(() => {
  const M = window.__polyModule;
  const ctx = window.__polyPlaybackCtx || window.__polyEngineCtx;
  const count = M._poly_render(ctx, 0, 4, 120, 44100, 512, 1, 0, 0, 0, 1);
  const first = M._poly_event_buffer(ctx) >> 3;
  return Array.from({ length: count }, (_, i) => {
    const [at, pitch, velocity] = M.HEAPF64.subarray(first + i * 6, first + i * 6 + 3);
    return `${Math.round(at * 1e4) / 1e4}:${pitch}:${Math.round(velocity * 127)}`;
  }).sort();
});
const pieceText = (page) => page.evaluate(() => JSON.stringify(window.PolyHost.getState().piece));

for (const playing of [false, true]) {
  test(`a passage is copied to a scene, and edited and heard there${playing ? ' while the song plays' : ''}`, async ({ page }) => {
    await open(page);
    const desk = await page.locator('.strip .nm b').allTextContents();
    await load(page);
    if (playing) await play(page);
    const piece = await pieceText(page);
    const inPiece = await heardBar(page);
    await page.locator('#piece [data-copy="B"]').click();

    await expect(page.locator('#desk')).toBeVisible();
    await expect(page.locator('#scB')).toHaveClass(/\bon\b/);
    await expect(page.locator('#scB')).toBeFocused();
    await expect(page.locator('#presetName')).toHaveText('readme: A');
    await expect(page.locator('#specPanel')).toContainText('Copied A to scene B, where you can edit it.');
    expect(await page.locator('.strip .nm b').allTextContents()).toEqual(['kick', 'hat']);
    expect(await heardBar(page)).toEqual(inPiece);

    await page.locator('.strip[data-lane="0"] .ex').click();
    await page.getByRole('button', { name: 'kick step 2', exact: true }).click();
    // The kick is a loop of four steps, so a step more is a note more in each beat.
    await expect.poll(async () => (await heardBar(page)).filter((note) => !inPiece.includes(note))).toEqual(
      ['0.25:36:64', '1.25:36:64', '2.25:36:64', '3.25:36:64']);

    await page.locator('#pieceBtn').click();
    expect(await pieceText(page)).toBe(piece);
    expect(await heardBar(page)).toEqual(inPiece);
    await page.locator('#scA').click();
    expect(await page.locator('.strip .nm b').allTextContents()).toEqual(desk);
  });
}

test('the passage that is shown is copied, by keyboard, and going back undoes it', async ({ page }) => {
  await open(page);
  const desk = await page.locator('.strip .nm b').allTextContents();
  await load(page);
  await entries(page).nth(1).click();
  await page.locator('#piece [data-copy="A"]').focus();
  await page.keyboard.press('Space');
  await expect(page.locator('#presetName')).toHaveText('readme: B');
  expect(await page.evaluate(() => window.__polyAudioProbe.playing)).toBe(false);
  await page.locator('.spec-undo').click();
  await expect(page.locator('#specPanel')).toContainText('Scene A is back as it was.');
  await expect(page.locator('#piece')).toBeVisible();
  await page.locator('#scA').click();
  await expect(page.locator('#presetName')).toHaveText('Deep House');
  expect(await page.locator('.strip .nm b').allTextContents()).toEqual(desk);
});

// The native side is played by the test: it hears what the page sends, and answers as
// web_ui_view.cpp does.
test.describe('in the plugin', () => {
  const held = {
    label: 'song', lengthPpq: 7, laneNames: ['kick', 'hat'], laneNotes: [36, 42],
    passages: [
      { name: 'A', barPpq: 4, lanes: [{ lane: 0, subdivision: 4, pattern: [1], accents: [0] }] },
      { name: 'B', barPpq: 0, lanes: [{ lane: 1, subdivision: 8, pattern: [1, 0], accents: [1.217, 0] }] },
    ],
    entries: [{ passage: 0, lengthPpq: 4 }, { passage: 1, lengthPpq: 3 }],
  };
  const push = (page, pieceStart = { bar: 1, ppq: 0, repeat: false }) => page.evaluate(([piece, start]) => {
    window.polyHostPush({ type: 'state', state: { ...window.PolyMockHost.getState(), piece, plays: 'piece', pieceStart: start } });
  }, [held, pieceStart]);
  const frame = (page, piece) => page.evaluate((position) => {
    window.polyHostPush({ type: 'frame', frame: { t8: 0, playing: true, convLeft: 120, lanes: [], piece: position } });
  }, piece);
  const open = async (page) => {
    await bootEmbedded(page);
    await page.evaluate(() => {
      window.__sent = [];
      window.polyHostCall = (json) => window.__sent.push(JSON.parse(json));
    });
    await push(page);
  };

  test('choices are sent, and what comes back is shown', async ({ page }) => {
    await open(page);
    await page.locator('#piece .pc-repeat').click();
    await page.locator('#piece .pc-start').fill('9');
    await page.locator('#piece .pc-start').press('Tab');
    await page.locator('#pieceBtn').click();
    expect(await page.evaluate(() => window.__sent.map(({ type, name, payload }) => [type, name, payload]))).toEqual([
      ['action', 'setPieceRepeat', { on: true }], ['action', 'setPieceStart', { bar: 9 }], ['action', 'choosePiece', {}]]);
    await push(page, { bar: 9, ppq: 32, repeat: true });
    await expect(page.locator('#piece .pc-repeat')).toHaveAttribute('aria-pressed', 'true');
    await frame(page, { where: 'before', entry: 0, pass: 0, ppq: 0 });
    await expect(status(page)).toHaveText('Starts at bar 9');
    await frame(page, { where: 'playing', entry: 1, pass: 2, ppq: 2.6 });
    await expect(status(page)).toHaveText('Playing B, beat 3 of 3, time 3 through');
    expect(await lanes(page)).toEqual([['hat', '1.1.1.1.', 5]]);
  });

  test('the passage to copy is sent, and Export says what it saves', async ({ page }) => {
    await open(page);
    await expect(page.locator('#exportBtn')).toHaveAttribute('title', /whole piece/);
    await page.locator('#piece .pc-entry').nth(1).click();
    await page.locator('#piece [data-copy="B"]').click();
    expect(await page.evaluate(() => window.__sent.at(-1))).toMatchObject({ name: 'copyPassage', payload: { passage: 1, scene: 'B' } });
    await page.evaluate(() => {
      window.polyHostPush({ type: 'state', state: { ...window.PolyMockHost.getState(), piece: null, plays: 'scenes' } });
      window.polyHostPush({ type: 'specResult', result: { ok: true, action: 'copy', name: '<b>B</b>', scene: 'B',
        piece: false, laneNames: ['hat'], notices: [], refusals: [] } });
    });
    await expect(page.locator('#specPanel')).toContainText('Copied <b>B</b> to scene B');
    await expect(page.locator('.spec-undo')).toBeVisible();
    await expect(page.locator('#exportBtn')).toHaveAttribute('title', /current pattern/);
  });

  test('a state that says the same leaves a bar being typed, and the passage chosen', async ({ page }) => {
    await open(page);
    await page.locator('#piece .pc-entry').nth(1).click();
    await page.locator('#piece .pc-start').focus();
    await page.keyboard.press('ControlOrMeta+a');
    await page.keyboard.type('12');
    await push(page);
    await expect(page.locator('#piece .pc-start')).toHaveValue('12');
    await expect(page.locator('#piece .pc-passage')).toHaveText('B');
  });

  test('the note map lists the notes of the piece\'s lanes', async ({ page }) => {
    await open(page);
    await page.locator('#noteMapBtn').click();
    if (!(await page.locator('.notemap-lanes').count())) await page.locator('[data-nmview]').click();
    expect(await page.locator('.notemap-lanes .ni').allTextContents()).toEqual(['36', '42']);
  });
});

test('a control that is off does not keep the keyboard', async ({ page }) => {
  await open(page);
  await page.locator('#loadBtn').focus();
  for (const next of ['capBars', 'armBtn']) {
    await page.keyboard.press('Tab');
    expect(await page.evaluate(() => document.activeElement.id)).toBe(next);
  }
  await page.keyboard.press('Tab');
  expect(await page.evaluate(() => document.activeElement.id)).not.toBe('armBtn');
});

test.describe('it fits', () => {
  const inside = (page) => page.evaluate(() => {
    const win = document.getElementById('win').getBoundingClientRect();
    const out = [];
    for (const el of document.querySelectorAll('#piece .pc-bar > *, #piece .pc-entries, #piece .pc-status, #piece h2, #piece .pc-lanes, #chrome .right > *')) {
      const r = el.getBoundingClientRect();
      if (r.width && (r.left < win.left - 1 || r.right > win.right + 1 || r.bottom > win.bottom + 1)) out.push(el.className || el.id);
    }
    if (document.documentElement.scrollWidth > innerWidth) out.push('the page scrolls sideways');
    return out;
  });
  for (const [width, height] of [[1200, 800], [1200, 520], [700, 700]]) {
    test(`at ${width}×${height}, with the largest piece Poly reads`, async ({ page }) => {
      await page.setViewportSize({ width, height });
      await open(page);
      await load(page, pieceAtTheLimits(), `${'a very long name for a piece '.repeat(6)}.json`);
      await expect(entries(page)).toHaveCount(64);
      expect(await inside(page)).toEqual([]);
      const last = 64 * 256 - 1;
      await songAt(page, last);
      await expect.poll(() => nowEntry(page)).toBe(63);
      expect(await page.evaluate(() => {
        const box = document.querySelector('#piece .pc-entries').getBoundingClientRect();
        const r = document.querySelector('#piece .pc-entry.now').getBoundingClientRect();
        return r.left >= box.left - 1 && r.right <= box.right + 1;
      }), 'the playing entry is in sight').toBe(true);
      for (const id of ['#pieceBtn', '#loadBtn']) await page.locator(id).click({ trial: true });
    });
  }
});
