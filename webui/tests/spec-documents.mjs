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
