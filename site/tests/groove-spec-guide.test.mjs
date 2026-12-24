// The guide says how to load a groove spec, and its example is one Poly loads
// (groove-spec M003/S02, PS26). The example is one file: the page shows it and
// offers it, tests/host/groove_spec_host_tests.cpp loads it, and so does the
// Cubase test.
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { existsSync, readFileSync } from 'node:fs';
import { dirname, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

const REPO = resolve(dirname(fileURLToPath(import.meta.url)), '..', '..');
const read = (p) => readFileSync(resolve(REPO, p), 'utf8');

const guide = read('site/src/content/docs/guide-using-poly.mdx');
const section = guide.split(/^## /m).find((s) => s.startsWith('Playing a Groove Spec')) ?? '';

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
  const types = read('engine/include/poly/types.h');
  const constant = (name) => Number(types.match(new RegExp(`\\b${name}\\s*=\\s*(\\d+)`))[1]);
  assert.ok(section.includes(`more than **${constant('kMaxLanes')} lanes**`));
  assert.ok(section.includes(`more than **${constant('kMaxSteps')} pulses**`));
  assert.match(read('engine/src/groove_spec.cpp') + read('engine/include/poly/groove_spec.h'), /64 \* 1024|65536/);
  assert.ok(section.includes('larger than **64 KB**'));
});
