// groove-spec documents shared by the specs that load them (groove-spec M002).

// The final document of groove-spec's README, and the hits it says the lanes have.
export const README = `{"schemaVersion": 1,
 "ensemble": {"lanes": {
   "kick": {"pulse": "1/16"},
   "snare": {"pulse": "1/16"},
   "hat": {"pulse": "1/16"}}},
 "patterns": {
   "four": {"euclid": [4, 16]},
   "backbeat": {"fixed": [4, 12], "steps": 16}},
 "statements": [
   {"play": {"lane": "kick", "pattern": {"ref": "four"}, "accent": {"residue": [16, [0]]}}},
   {"play": {"lane": "snare", "pattern": {"ref": "backbeat"}}},
   {"play": {"lane": "hat", "pattern": {"complement": {"union": [{"ref": "four"}, {"ref": "backbeat"}]}},
             "accent": {"residue": [4, [2]]}}}]}`;
export const README_HITS = {
  kick: { onsets: [0, 4, 8, 12], accented: [0] },
  snare: { onsets: [4, 12], accented: [] },
  hat: { onsets: [1, 2, 3, 5, 6, 7, 9, 10, 11, 13, 14, 15], accented: [2, 6, 10, 14] },
};

// One lane playing `pattern`, beside named patterns.
export const oneLane = (pattern, { lane = 'a', patterns = {}, pulse = '1/16' } = {}) =>
  JSON.stringify({
    schemaVersion: 1,
    ensemble: { lanes: { [lane]: { pulse } } },
    patterns,
    statements: [{ play: { lane, pattern } }],
  });

// The union of every 7th and every 11th pulse repeats after 77.
export const SIEVE_77 = oneLane({ union: [{ residue: [7, [0]] }, { residue: [11, [0]] }] }, { lane: 'sieve' });

// Named patterns of 65,536 pulses, all sounding, each the one before turned by a pulse.
// The whole chain reduces to one pulse, so it loads until groove-spec's work limit.
export function chainOf(names) {
  const patterns = { n0: { euclid: [65536, 65536] } };
  for (let i = 1; i < names; i++) patterns[`n${i}`] = { rotate: [{ ref: `n${i - 1}` }, 1] };
  return oneLane({ ref: `n${names - 1}` }, { patterns });
}

// The text that takes the most memory to read, for its size: one-digit numbers.
export function zeros(bytes) {
  const [head, tail] = oneLane({ fixed: ['@'], steps: 64 }).split('"@"');
  const room = bytes - head.length - tail.length;
  const list = '0' + ',0'.repeat(Math.floor((room - 1) / 2));
  return head + list + ' '.repeat(room - list.length) + tail;
}

// Every `archetype` is a refusal of its own, and each is located by a path that holds the
// pattern's name, so a long name used often takes a great deal of memory to refuse.
export const longName = (characters, uses) =>
  oneLane({ euclid: [4, 16] }, {
    patterns: { ['n'.repeat(characters)]: { union: Array.from({ length: uses }, () => ({ archetype: 1 })) } },
  });

// Lanes of 65,536 pulses, all sounding. groove-spec works all of them out before it checks
// an engine's limits, so a few of these once ran the engine out of memory.
const heavyLanes = (lanes) => Array.from({ length: lanes }, (_, i) => `l${i}`);
const heavyStatements = (lanes) =>
  heavyLanes(lanes).map((lane) => ({ play: { lane, pattern: { euclid: [65536, 65536] } } }));
const heavyEnsemble = (lanes) => ({
  lanes: Object.fromEntries(heavyLanes(lanes).map((lane) => [lane, { pulse: '1/16' }])),
});
export const heavyGroove = (lanes) =>
  JSON.stringify({ schemaVersion: 1, ensemble: heavyEnsemble(lanes), statements: heavyStatements(lanes) });
export const heavyArrangement = (passages, lanes) =>
  JSON.stringify({
    schemaVersion: 2,
    ensemble: heavyEnsemble(lanes),
    passages: Object.fromEntries(
      Array.from({ length: passages }, (_, i) => [`p${i}`, { statements: heavyStatements(lanes) }]),
    ),
    arrangement: [{ passage: 'p0', pulses: 16, of: 'l0' }],
  });

// An arrangement that meets every limit Poly has: 8 passages of 8 lanes, 64 pulses long
// with 4 accent levels, in 64 entries that last 4,096 whole notes, in 64 KB of text.
export function pieceAtTheLimits() {
  const lanes = heavyLanes(8);
  const accent = [0, 1, 2, 3].map((level) => ({ residue: [64, [level, level + 32]] }));
  const statements = (turn) =>
    lanes.map((lane, i) => ({ play: { lane, pattern: { complement: { fixed: [63 - i - turn], steps: 64 } }, accent } }));
  const names = Array.from({ length: 8 }, (_, i) => `passage-${i}`);
  const document = JSON.stringify({
    schemaVersion: 2,
    ensemble: heavyEnsemble(8),
    passages: Object.fromEntries(names.map((name, i) => [name, { statements: statements(i) }])),
    arrangement: Array.from({ length: 64 }, (_, i) => ({ passage: names[i % 8], pulses: 64 * 16, of: 'l0' })),
  });
  return document.padEnd(65536);
}

// The README's piece: A for 8 bars, B for 12 and A again for 4.
export const README_PIECE = JSON.stringify({
  schemaVersion: 2,
  ensemble: { lanes: { kick: { pulse: '1/16' }, hat: { pulse: '1/16' } } },
  meter: '4/4',
  passages: {
    A: { statements: [
      { play: { lane: 'kick', pattern: { euclid: [4, 16] } } },
      { play: { lane: 'hat', pattern: { residue: [2, [0]] }, accent: [{ meter: 'bar' }, { meter: 'half' }] } }] },
    B: { statements: [{ play: { lane: 'hat', pattern: { residue: [4, [2]] } } }] },
  },
  arrangement: [{ passage: 'A', bars: 8 }, { passage: 'B', bars: 12 }, { passage: 'A', bars: 4 }],
});

// Drop a file on the first element matching `target`, as a person would.
export const drop = (page, target, content, name) =>
  page.evaluate(
    ([sel, data, fileName]) => {
      const dataTransfer = new DataTransfer();
      dataTransfer.items.add(new File([typeof data === 'string' ? data : new Uint8Array(data)], fileName));
      const el = document.querySelector(sel);
      for (const type of ['dragover', 'drop'])
        el.dispatchEvent(new DragEvent(type, { bubbles: true, cancelable: true, dataTransfer }));
    },
    [target, content, name],
  );

// One bar of eighth notes at 120 BPM with hits on 0, 2, 4, 5 and 7.
export function midiLoop() {
  const track = [];
  let now = 0;
  const event = (tick, ...bytes) => {
    const wait = tick - now;
    if (wait >= 128) track.push(0x80 | (wait >> 7));
    track.push(wait & 0x7f, ...bytes);
    now = tick;
  };
  for (const step of [0, 2, 4, 5, 7]) {
    event(step * 240, 0x90, 36, 100);
    event(step * 240 + 120, 0x80, 36, 0);
  }
  event(1920, 0xff, 0x2f, 0);
  return [0x4d, 0x54, 0x68, 0x64, 0, 0, 0, 6, 0, 0, 0, 1, 0x01, 0xe0, 0x4d, 0x54, 0x72, 0x6b, 0, 0, 0, track.length, ...track];
}
