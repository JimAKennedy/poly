// The guide says how to load a groove spec (groove-spec M003/S02, PS26) and a piece
// (groove-spec-v2 M003/S04, GV29), and its examples are ones Poly loads. Each example is one
// file: the page shows it and offers it, tests/host/groove_spec_host_tests.cpp loads it, and
// so do the Cubase tests.
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { existsSync, readFileSync } from 'node:fs';
import { dirname, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

const REPO = resolve(dirname(fileURLToPath(import.meta.url)), '..', '..');
const read = (p) => readFileSync(resolve(REPO, p), 'utf8');

const guide = read('site/src/content/docs/guide-using-poly.mdx');
const sectionNamed = (name) => guide.split(/^## /m).find((s) => s.startsWith(name)) ?? '';
const section = sectionNamed('Playing a Groove Spec');
const pieces = sectionNamed('Playing a Piece');
const constantIn = (path, name) => Number(read(path).match(new RegExp(`\\b${name}\\s*=\\s*(\\d+)`))[1]);

test('the guide has the section, after the scenes it depends on', () => {
  const at = (heading) => guide.indexOf(`\n## ${heading}\n`);
  assert.ok(at('Scene Chaining') > 0 && at('Playing a Groove Spec') > at('Scene Chaining'));
});

test('the page shows and offers the example file itself', () => {
  assert.match(guide, /^import (\w+) from '\.\.\/\.\.\/\.\.\/public\/examples\/groove-spec\.json\?raw';$/m);
  assert.ok(section.includes('<Code code={grooveSpecExample}'));
  assert.ok(section.includes('<a href="/examples/groove-spec.json" download>'));
});

test('the example is the document the plugin and the preview are both held to', () => {
  const { documents } = JSON.parse(read('tests/fixtures/groove-spec-set.json'));
  const { text } = documents.find((d) => d.name === 'readme');
  assert.deepEqual(JSON.parse(read('site/public/examples/groove-spec.json')), JSON.parse(text));
});

test('the section says where the language and the parameters are described', () => {
  assert.ok(section.includes('](https://github.com/JimAKennedy/groove-spec)'));
  const [, doc] = section.match(/poly\/blob\/main\/(docs\/[\w-]+\.md)\)/) ?? [];
  assert.ok(doc && existsSync(resolve(REPO, doc)), `the parameter reference is missing: ${doc}`);
});

// The limits stated are the ones the engine declares.
test('the limits it gives are the ones Poly has', () => {
  const constant = (name) => constantIn('engine/include/poly/types.h', name);
  assert.ok(section.includes(`more than **${constant('kMaxLanes')} lanes**`));
  assert.ok(section.includes(`more than **${constant('kMaxSteps')} pulses**`));
  assert.match(read('engine/src/groove_spec.cpp') + read('engine/include/poly/groove_spec.h'), /64 \* 1024|65536/);
  assert.ok(section.includes('larger than **64 KB**'));
});

test('the guide has the section on pieces, right after the one on groove specs', () => {
  const headings = [...guide.matchAll(/^## (.+)$/gm)].map((m) => m[1]);
  assert.equal(headings[headings.indexOf('Playing a Groove Spec') + 1], 'Playing a Piece');
  assert.ok(section.includes('(#playing-a-piece)'));
});

test('the page shows and offers the example piece itself', () => {
  assert.match(guide, /^import (\w+) from '\.\.\/\.\.\/\.\.\/public\/examples\/groove-spec-piece\.json\?raw';$/m);
  assert.ok(pieces.includes('<Code code={grooveSpecPiece}'));
  assert.ok(pieces.includes('<a href="/examples/groove-spec-piece.json" download>'));
});

test('the example piece is the document the plugin and the preview are both held to', () => {
  const { documents } = JSON.parse(read('tests/fixtures/groove-spec-set.json'));
  const { text } = documents.find((d) => d.name === "the guide's piece");
  assert.deepEqual(JSON.parse(read('site/public/examples/groove-spec-piece.json')), JSON.parse(text));
  assert.ok(JSON.parse(text).arrangement.length > 1);
});

test('the limits it gives for a piece are the ones Poly has', () => {
  const constant = (name) => constantIn('engine/include/poly/piece.h', name);
  assert.ok(pieces.includes(`more than **${constant('kMaxPassages')} passages**`));
  assert.ok(pieces.includes(`more than **${constant('kMaxPieceEntries')} entries**`));
  assert.ok(pieces.includes(`longer than **${constant('kMaxPieceWholeNotes').toLocaleString('en-US')} bars of 4/4**`));
});

test('it says how a piece differs from a scene chain, and names the controls the page has', () => {
  assert.ok(pieces.includes('](#scene-chaining)'));
  const page = read('webui/index.html');
  for (const control of ['Starts at bar', 'Repeat', 'Piece', 'Copy to A', 'Copy to B']) {
    assert.ok(pieces.includes(`**${control}**`), `the guide does not name ${control}`);
    assert.ok(page.includes(control) || read('webui/piece-view.js').includes(control), `the page has no ${control}`);
  }
});

test('no page says that Poly refuses an arrangement', () => {
  assert.doesNotMatch(section, /an \*\*arrangement\*\*/);
  assert.match(read('README.md'), /\*\*Groove specs\*\*.*piece/);
});
