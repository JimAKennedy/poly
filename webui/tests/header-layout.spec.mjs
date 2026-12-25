import { test, expect } from '@playwright/test';
import { bootEmbedded } from './test-helpers.mjs';

// The plugin's window is always 1160 wide. The fonts are not always the same: Windows has a wider
// one. So the header has to hold whatever it shows, on a second row when it must.

const STATES = {
  'as it opens': [{ preset: 'Init', seed: 0 }, {}],
  'at its fullest': [{ preset: 'Banda-Linda: Aga-torumo', seed: 987654 },
    { capState: 2, capBars: 32, capProg: 12, tsNum: 15, tsDen: 16, tempo: 239.5 }],
  'while morphing': [{ scene: 'Morph', seed: 987654 }, { capState: 2, capBars: 32, capProg: 12 }],
};

async function show(page, [state, frame]) {
  await page.evaluate(([o, f]) => {
    const now = window.PolyMockHost.getState();
    const base = { ...now, tempo: 0, piece: null, plays: 'scenes', pieceStart: { bar: 1, ppq: 0, repeat: false } };
    for (let i = 1; i < 33; i++) window.polyHostPush({ type: 'state', state: { ...base, seed: 900000 + i } });
    const last = { ...base, ...o };
    window.polyHostPush({ type: 'state', state: last });
    window.polyHostPush({ type: 'frame', frame: { t8: 0, playing: false, convLeft: 120, tsNum: 4, tsDen: 4,
      capState: 0, capBars: 8, capProg: 0, lanes: last.lanes.map(() => ({ ph: 0, step: 0 })), ...f } });
  }, [state, frame]);
}

// The pairs that overlap or nearly touch, what sticks out of the header, and how many rows it has.
const faults = (page) => page.evaluate(() => {
  const chrome = document.getElementById('chrome').getBoundingClientRect();
  const parts = [...document.querySelectorAll(
    '#chrome .logo, #play, #chrome .tempo, #presetName, #chrome .seed-read, #chrome .seed-nav button, '
    + '#chrome .right .chip, #morphSlider, #conv')]
    .filter((e) => e.offsetWidth)
    .map((e) => ({ name: e.id || e.className, r: e.getBoundingClientRect() }));
  const found = [];
  for (const { name, r } of parts)
    if (r.left < chrome.left || r.right > chrome.right || r.top < chrome.top || r.bottom > chrome.bottom)
      found.push(`${name} sticks out`);
  parts.forEach((a, i) => parts.slice(i + 1).forEach((b) => {
    const beside = Math.max(a.r.left, b.r.left) - Math.min(a.r.right, b.r.right);
    const below = Math.max(a.r.top, b.r.top) - Math.min(a.r.bottom, b.r.bottom);
    if (beside < 1.5 && below < 1.5) found.push(`${a.name} meets ${b.name}`);
  }));
  const below = document.getElementById('desk').getBoundingClientRect().top;
  if (below < chrome.bottom - 1) found.push('the lanes lie under the header');
  return { found, height: Math.round(chrome.height), parts: parts.length };
});

for (const [name, what] of Object.entries(STATES)) {
  test(`the header holds what it shows ${name}`, async ({ page }) => {
    await page.setViewportSize({ width: 1160, height: 760 });
    await bootEmbedded(page);
    await show(page, what);
    const plain = await faults(page);
    expect(plain.parts).toBeGreaterThan(12);
    expect(plain.found).toEqual([]);
    // With this Mac's font it is one row, and the lanes keep their height.
    if (process.platform === 'darwin') expect(plain.height).toBe(54);

    await page.addStyleTag({ content: '#chrome * { letter-spacing: .3em !important; }' });
    const wide = await faults(page);
    expect(wide.found).toEqual([]);
    if (name === 'at its fullest') expect(wide.height).toBeGreaterThan(54);
    for (const width of [900, 560]) {
      await page.setViewportSize({ width, height: 760 });
      expect((await faults(page)).found, `${width} wide`).toEqual([]);
    }
  });
}

test('the header shows the tempo of the song', async ({ page }) => {
  await bootEmbedded(page);
  const tempo = page.locator('#tempoVal');
  await show(page, [{}, { tempo: 97.5 }]);
  await expect(tempo).toHaveText('97.5');
  // The plugin's state says 0, as it does not know. That must not wipe out what a frame said.
  await page.evaluate(() => window.polyHostPush({ type: 'state', state: { ...window.PolyMockHost.getState(), tempo: 0 } }));
  await expect(tempo).toHaveText('97.5');
});
