#!/usr/bin/env node
// check-release-workflow.mjs — contract test for .github/workflows/release.yml
// (M030 S01). The release workflow cannot be exercised by a real tag push inside
// CI/the sandbox, so this committed node:test script locks its SHAPE and turns
// regressions into a red build:
//   - someone re-adding a Linux/ubuntu build leg (banned by D029/D030),
//   - dropping the macOS dual-arch (universal) flag,
//   - breaking the tag trigger (e.g. adding branch/PR triggers),
//   - renaming/mis-encoding the platform zip assets, or
//   - unwiring the release-publish job (permissions, gh-release, notes body).
//
// It ALSO proves scripts/gen-release-notes.mjs emits a non-empty body for the
// shipping CHANGELOG sections (0.1.0 / the version CMakeLists.txt declares), because that step runs at
// tag time and would otherwise fail the real Release.
//
// Node has no built-in YAML parser and this repo carries no YAML dependency, so
// assertions parse release.yml with targeted structural matches rather than a
// full YAML load — matching how the other scripts/check-*.mjs contract checks
// assert on focused structure. Run: `node --test scripts/check-release-workflow.mjs`.

import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { execFileSync } from 'node:child_process';
import { dirname, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

const HERE = dirname(fileURLToPath(import.meta.url));
const REPO = resolve(HERE, '..');
const WF_PATH = resolve(REPO, '.github', 'workflows', 'release.yml');
const GEN = resolve(REPO, 'scripts', 'gen-release-notes.mjs');

const wf = readFileSync(WF_PATH, 'utf8');

// The build matrix legs are the ONLY lines shaped `- os: <runner>`. The release
// job selects its runner with `runs-on: ubuntu-latest`, which uses `runs-on:`,
// not `- os:`, so this cleanly isolates the shipping build legs from the
// (legitimately ubuntu) release-publish job.
function matrixLegs(src) {
  return [...src.matchAll(/^\s*-\s*os:\s*(\S+)/gm)].map((m) => m[1]);
}

test('workflow file exists and is non-empty', () => {
  assert.ok(wf.trim().length > 0, 'release.yml is empty');
});

test('triggers ONLY on push of v*.*.* tags — not branches or PRs', () => {
  // The semver tag glob must be present under on.push.tags.
  assert.match(
    wf,
    /tags:\s*\n\s*-\s*'v\*\.\*\.\*'/,
    'missing on.push.tags: v*.*.* trigger',
  );
  // Guard against accidental broadening of the trigger surface.
  assert.doesNotMatch(wf, /pull_request/, 'release must not trigger on pull_request');
  assert.doesNotMatch(
    wf,
    /^\s*branches:/m,
    'release must not trigger on branch pushes (no on.push.branches)',
  );
});

test('build matrix has exactly two shipping legs: macos-15 and windows-2022', () => {
  const legs = matrixLegs(wf);
  assert.equal(legs.length, 2, `expected 2 build legs, found ${legs.length}: ${legs}`);
  assert.deepEqual(
    [...legs].sort(),
    ['macos-15', 'windows-2022'],
    `unexpected build legs: ${legs}`,
  );
});

test('NO linux/ubuntu build leg (D029/D030: Poly ships no Linux VST3)', () => {
  const legs = matrixLegs(wf);
  const banned = legs.filter((os) => /ubuntu|linux/i.test(os));
  assert.equal(banned.length, 0, `banned Linux build leg present: ${banned}`);
});

test('macOS leg builds a UNIVERSAL binary (both arches, quoted so ; survives)', () => {
  // Anchor to the cmake-args LINE, not just anywhere in the file — the header
  // comment also mentions the flag, so a file-wide match would pass even if the
  // real build arg dropped it.
  assert.match(
    wf,
    /cmake-args:.*CMAKE_OSX_ARCHITECTURES="arm64;x86_64"/,
    'macOS leg must set -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64" on its cmake-args (quotes load-bearing)',
  );
});

test('assets are named to encode platform (macos-universal / windows-x64 zips)', () => {
  assert.match(wf, /asset:\s*macos-universal/, 'missing macos-universal asset label');
  assert.match(wf, /asset:\s*windows-x64/, 'missing windows-x64 asset label');
  // Each packaging step names the zip poly-<tag>-<asset>.zip via matrix.asset.
  assert.match(
    wf,
    /poly-\$\{GITHUB_REF_NAME\}-\$\{\{\s*matrix\.asset\s*\}\}\.zip/,
    'macOS packaging must name the zip poly-<ref>-<asset>.zip',
  );
  assert.match(
    wf,
    /poly-\$env:GITHUB_REF_NAME-\$\{\{\s*matrix\.asset\s*\}\}\.zip/,
    'Windows packaging must name the zip poly-<ref>-<asset>.zip',
  );
});

test('least-privilege permissions: default read, release job elevates to write', () => {
  assert.match(wf, /permissions:\s*\n\s*contents:\s*read/, 'missing default contents: read');
  assert.match(wf, /permissions:\s*\n\s*contents:\s*write/, 'release job must elevate to contents: write');
});

test('release job is wired: needs build, generates notes, publishes via gh-release', () => {
  assert.match(wf, /needs:\s*build/, 'release job must depend on the build job');
  assert.match(
    wf,
    /node scripts\/gen-release-notes\.mjs/,
    'release job must generate notes from CHANGELOG via gen-release-notes.mjs',
  );
  assert.match(wf, /softprops\/action-gh-release/, 'release job must publish via softprops/action-gh-release');
  assert.match(wf, /body_path:\s*release-notes\.md/, 'gh-release must use the generated notes as body');
  assert.match(wf, /fail_on_unmatched_files:\s*true/, 'gh-release must fail if no zip assets matched');
});

// --- S02 gate: VST3 validator + pluginval must run on the exact release
// binaries BEFORE any zip asset is packaged. These lock the gate against a
// future edit silently dropping the validator flag, unpinning pluginval,
// weakening strictness, or reordering pluginval after packaging. ---

// Every build-leg's cmake invocation is on a `cmake-args:` line (the header
// comment mentions the flag too, so match the arg LINES, not the whole file).
function cmakeArgsLines(src) {
  return [...src.matchAll(/^\s*cmake-args:.*/gm)].map((m) => m[0]);
}

// File-order index of the first step whose `name:` matches the pattern (-1 if
// absent). Used to assert pluginval precedes packaging in the leg.
function stepIndex(src, pattern) {
  const m = src.match(new RegExp(`^\\s*-\\s*name:\\s*${pattern}.*$`, 'm'));
  return m ? m.index : -1;
}

test('BOTH build legs pass -DSMTG_RUN_VST_VALIDATOR=ON to cmake', () => {
  const lines = cmakeArgsLines(wf);
  assert.equal(lines.length, 2, `expected 2 cmake-args lines, found ${lines.length}`);
  for (const line of lines) {
    assert.match(
      line,
      /-DSMTG_RUN_VST_VALIDATOR=ON/,
      `cmake-args leg missing SMTG_RUN_VST_VALIDATOR=ON: ${line.trim()}`,
    );
  }
});

test('pluginval runs on BOTH legs (macOS + Windows steps present)', () => {
  const legs = [...wf.matchAll(/^\s*-\s*name:\s*Run pluginval/gm)];
  assert.equal(legs.length, 2, `expected 2 "Run pluginval" steps, found ${legs.length}`);
  assert.match(wf, /name:\s*Run pluginval \(macOS\)/, 'missing macOS pluginval step');
  assert.match(wf, /name:\s*Run pluginval \(Windows\)/, 'missing Windows pluginval step');
});

test('pluginval is PINNED to v1.0.4 (no floating releases/latest)', () => {
  assert.match(
    wf,
    /releases\/download\/v1\.0\.4\/pluginval_macOS\.zip/,
    'macOS pluginval must download the pinned v1.0.4 macOS zip',
  );
  assert.match(
    wf,
    /releases\/download\/v1\.0\.4\/pluginval_Windows\.zip/,
    'Windows pluginval must download the pinned v1.0.4 Windows zip',
  );
  assert.doesNotMatch(
    wf,
    /pluginval\/releases\/latest/,
    'pluginval must be pinned to v1.0.4, not releases/latest',
  );
});

test('pluginval strictness/flags are locked on BOTH legs (level 8, GUI tests on, 120s)', () => {
  const strictness = [...wf.matchAll(/--strictness-level\s+8\b/g)];
  assert.equal(strictness.length, 2, `expected --strictness-level 8 on both legs, found ${strictness.length}`);
  // OS16 (open-source-launch M003/S02): the editor is a WebView, the likeliest
  // source of a host crash on open, close and reopen, and the release legs are
  // the configuration that ships. Skipping pluginval's GUI tests there would
  // hide exactly that, so the flag must be absent on both legs.
  const skipGui = [...wf.matchAll(/--skip-gui-tests\b/g)];
  assert.equal(skipGui.length, 0, `expected no --skip-gui-tests on either leg (OS16), found ${skipGui.length}`);
  const timeout = [...wf.matchAll(/--timeout-ms\s+120000\b/g)];
  assert.equal(timeout.length, 2, `expected --timeout-ms 120000 on both legs, found ${timeout.length}`);
});

test('pluginval step PRECEDES packaging on both legs (validate before we ship)', () => {
  const pvMac = stepIndex(wf, 'Run pluginval \\(macOS\\)');
  const pkgMac = stepIndex(wf, 'Locate and package VST3 \\(macOS\\)');
  assert.ok(pvMac >= 0, 'missing macOS pluginval step');
  assert.ok(pkgMac >= 0, 'missing macOS packaging step');
  assert.ok(pvMac < pkgMac, 'macOS pluginval must run BEFORE packaging (else unvalidated zips ship)');

  const pvWin = stepIndex(wf, 'Run pluginval \\(Windows\\)');
  const pkgWin = stepIndex(wf, 'Locate and package VST3 \\(Windows\\)');
  assert.ok(pvWin >= 0, 'missing Windows pluginval step');
  assert.ok(pkgWin >= 0, 'missing Windows packaging step');
  assert.ok(pvWin < pkgWin, 'Windows pluginval must run BEFORE packaging (else unvalidated zips ship)');
});

// --- open-source-launch M001/S02 (OS03): the release tests what it ships.
// The macOS universal binary is built nowhere else — ci.yml builds arm64 only —
// so the one configuration that ships was the one whose tests never ran.
// ctest runs on BOTH legs after Build and BEFORE pluginval and packaging, so a
// failing test aborts the leg before any zip exists. ---
test('ctest runs on both legs after Build and before pluginval and packaging (OS03)', () => {
  const build = stepIndex(wf, 'Build');
  const tests = stepIndex(wf, 'Run tests');
  assert.ok(tests >= 0, 'missing "Run tests" step — the release must run ctest on the configuration it packages');
  assert.ok(build >= 0 && build < tests, '"Run tests" must come after Build');
  const pvMac = stepIndex(wf, 'Run pluginval \\(macOS\\)');
  const pvWin = stepIndex(wf, 'Run pluginval \\(Windows\\)');
  assert.ok(tests < pvMac && tests < pvWin, '"Run tests" must run before pluginval on both legs');
  const stepBody = wf.slice(tests, Math.min(pvMac, pvWin));
  assert.match(
    stepBody,
    /ctest --test-dir build --build-config Release --output-on-failure/,
    '"Run tests" must invoke ctest on build/ with --build-config Release (the Visual Studio generator needs it)',
  );
  assert.doesNotMatch(stepBody, /\n\s+if:/, '"Run tests" must be unconditional — it runs on both legs');
});

// --- open-source-launch M001/S02 (OS04): a downloader can verify what they
// got. The release job attaches SHA256SUMS over every zip and an
// actions/attest-build-provenance attestation per zip, with exactly the
// permissions the action documents (id-token + attestations) beside the
// contents: write it already held. ---
const ATTEST_ACTION = 'actions/attest-build-provenance@4d101475d8b20a2381f78447822ac1eab6504dd8'; // v4.2.2

test('release job holds the three grants provenance needs, and no more (OS04)', () => {
  const rel = wf.slice(wf.indexOf('\n  release:'));
  const perms = rel.match(/permissions:\s*\n((?:\s+[a-z-]+:\s*\w+\n)+)/);
  assert.ok(perms, 'release job has no permissions block');
  const grants = Object.fromEntries(
    [...perms[1].matchAll(/^\s+([a-z-]+):\s*(\w+)\s*$/gm)].map((m) => [m[1], m[2]]),
  );
  assert.deepEqual(
    grants,
    { contents: 'write', 'id-token': 'write', attestations: 'write' },
    'release job grants must be exactly contents/id-token/attestations: write — id-token and attestations are what attest-build-provenance needs; anything else is unexplained privilege',
  );
});

test('release publishes SHA256SUMS over every zip (OS04)', () => {
  const rel = wf.slice(wf.indexOf('\n  release:'));
  assert.match(rel, /sha256sum[^\n]*\*\.zip[^\n]*>\s*SHA256SUMS/, 'release job must write SHA256SUMS with sha256sum over the zips');
  assert.match(rel, /files:\s*\|?\s*\n?[^\n]*dist\/\*\.zip/, 'gh-release must still ship the zips');
  assert.match(rel, /dist\/SHA256SUMS/, 'gh-release files must include dist/SHA256SUMS');
  const sums = stepIndex(rel, 'Write checksums');
  const publish = stepIndex(rel, 'Publish GitHub Release');
  assert.ok(sums >= 0 && publish >= 0 && sums < publish, 'checksums must be written before the Release is published');
});

test('release attests build provenance for every zip with the pinned action (OS04)', () => {
  const rel = wf.slice(wf.indexOf('\n  release:'));
  assert.ok(rel.includes(`uses: ${ATTEST_ACTION}`), `release job must use ${ATTEST_ACTION} (SHA-pinned like every other action)`);
  // A block scalar since M007/S01, when the package joined the zips.
  assert.match(rel, /subject-path:\s*(?:\|\s*\n\s*)?['"]?dist\/\*\.zip/, 'attestation subject-path must cover dist/*.zip');
  const attest = stepIndex(rel, 'Attest build provenance');
  const publish = stepIndex(rel, 'Publish GitHub Release');
  assert.ok(attest >= 0 && attest < publish, 'attestation must precede publishing');
});

// --- open-source-launch M001/S02 (OS05): pluginval is executed, so the bytes
// executed are verified. Every `curl … pluginval.zip` in BOTH workflows is
// followed, before it is extracted, by a SHA-256 check against the digest pinned
// for that platform. Every action in the tree is SHA-pinned; this closes the
// one downloaded binary that was not. Digests computed from two fresh
// downloads of the v1.0.4 release assets on 2026-09-23. ---
// The tool is per platform, and the first push proved why: macOS has the
// Perl `shasum` and not coreutils' `sha256sum`; the Windows runner's git-bash
// has `sha256sum` and not `shasum` (PR #339's pluginval-windows job exited 127
// on it). Each asset is checked with the tool its runner actually has.
const PLUGINVAL_SHA256 = {
  pluginval_macOS: '3c4c533bda0c5059eea3ddaea752d757ee2025041f0f47e6bcb0e87f6082b29f',
  pluginval_Windows: 'c08e61ce3b96db41636f8ec7e76f4c7e2c13ebdac7fa1b5a1f52b4f32ec715ab',
};
const PLUGINVAL_CHECK_TOOL = {
  pluginval_macOS: 'shasum -a 256 -c',
  pluginval_Windows: 'sha256sum -c',
};
// Extraction is per platform for the same reason: the windows-2022 image
// stopped shipping `unzip` in git-bash in December 2026 (every
// pluginval-windows job exited 127 on it), so the Windows asset is expanded
// with PowerShell's Expand-Archive, which is part of Windows itself.
const PLUGINVAL_EXTRACT = {
  pluginval_macOS: 'unzip -q pluginval.zip',
  pluginval_Windows: 'pwsh -NoProfile -Command "Expand-Archive -Path pluginval.zip -DestinationPath . -Force"',
};
const CI_PATH = resolve(REPO, '.github', 'workflows', 'ci.yml');

test('every pluginval download in every workflow is verified against the pinned digest before it runs (OS05)', () => {
  const problems = [];
  let sites = 0;
  for (const [label, src] of [['release.yml', wf], ['ci.yml', readFileSync(CI_PATH, 'utf8')]]) {
    for (const m of src.matchAll(/^(\s*)curl [^\n]*pluginval\.zip https:[^\n]*\/(pluginval_(?:macOS|Windows))\.zip[^\n]*\n([\s\S]*?)^\s*(unzip -q pluginval\.zip|pwsh [^\n]*Expand-Archive[^\n]*pluginval\.zip[^\n]*)$/gm)) {
      sites += 1;
      const asset = m[2];
      const between = m[3];
      const extract = m[4];
      const want = PLUGINVAL_SHA256[asset];
      const tool = PLUGINVAL_CHECK_TOOL[asset];
      if (extract !== PLUGINVAL_EXTRACT[asset]) problems.push(`${label}: ${asset} is extracted with "${extract}", expected "${PLUGINVAL_EXTRACT[asset]}" (the tool that runner has)`);
      const check = between.match(new RegExp(`echo "([0-9a-f]{64})  pluginval\\.zip" \\| ${tool}(?=\\s|$)`, 'm'));
      if (!check) problems.push(`${label}: ${asset} is extracted with no "${tool}" between curl and extraction (the tool that runner has)`);
      else if (check[1] !== want) problems.push(`${label}: ${asset} is checked against ${check[1].slice(0, 12)}…, expected ${want.slice(0, 12)}…`);
    }
  }
  assert.equal(sites, 4, `expected 4 pluginval download sites across release.yml and ci.yml, found ${sites}`);
  assert.deepEqual(problems, [], 'unverified or mis-pinned pluginval downloads');
});

// --- S03 gate: macOS Developer ID codesign + Apple notarization + stapling.
// These steps run AFTER pluginval and BEFORE packaging, and each is gated on its
// signing secrets being non-empty so absent secrets SKIP (never fail) the step
// and the leg still ships an unsigned zip. These assertions lock that shape
// against a future edit dropping the hardened-runtime flag, un-gating the secret
// `if:`, removing notarytool --wait, dropping stapling, or reordering signing
// after packaging. (M030 S03, D031.) ---

// --- OS34 (open-source-launch M006/S02): an unsigned build cannot ship quietly ---
//
// The signing steps skip when the secrets are absent, and nothing said so. Each
// leg now records whether it signed, refuses to package unsigned unless the
// repository variable ALLOW_UNSIGNED_RELEASE is exactly 'true', and the release
// job writes a Signed: line into the body from what the legs recorded.

test('each leg refuses to ship unsigned unless ALLOW_UNSIGNED_RELEASE is true (OS34)', () => {
  const gates = [...wf.matchAll(/- name: Require signing or an explicit allowance/g)];
  assert.equal(gates.length, 2, `expected the gate step on both legs, found ${gates.length}`);
  const refs = [...wf.matchAll(/vars\.ALLOW_UNSIGNED_RELEASE/g)];
  assert.ok(refs.length >= 2, 'both gate steps must read vars.ALLOW_UNSIGNED_RELEASE');
  // Order on each leg: the gate after the last signing step and before packaging.
  const staple = wf.indexOf('- name: Staple notarization ticket (macOS)');
  const macGate = wf.indexOf('- name: Require signing or an explicit allowance');
  const macPack = wf.indexOf('- name: Locate and package VST3 (macOS)');
  assert.ok(staple < macGate && macGate < macPack, 'macOS gate must sit after stapling and before packaging');
  const winGate = wf.indexOf('- name: Require signing or an explicit allowance', macGate + 1);
  const winPack = wf.indexOf('- name: Locate and package VST3 (Windows)');
  assert.ok(winGate !== -1 && winGate < winPack, 'Windows gate must sit before Windows packaging');
  for (const idx of [macGate, winGate]) {
    const body = wf.slice(idx, wf.indexOf('- name:', idx + 1));
    assert.match(body, /exit 1/, 'the gate must fail the leg, not warn');
  }
});

test('each leg records whether it signed, and the release job says so in the body (OS34)', () => {
  const records = [...wf.matchAll(/- name: Record signing status \((macOS|Windows)\)/g)].map((m) => m[1]);
  assert.deepEqual(records, ['macOS', 'Windows'], 'both legs must record their signing status');
  assert.match(wf, /signed-\$\{\{ matrix\.asset \}\}\.txt|signed-\*\.txt/, 'the status file must be named per asset and travel with the zip');
  const append = wf.indexOf('- name: Append signing status to the body');
  const gen = wf.indexOf('- name: Generate release notes');
  const publish = wf.indexOf('- name: Publish GitHub Release');
  assert.ok(append !== -1, 'the release job must append the signing status to the body');
  assert.ok(gen < append && append < publish, 'the Signed line is appended after the notes are generated and before publishing');
  const body = wf.slice(append, publish);
  assert.match(body, /Signed:/, 'the appended line must begin with Signed:');
  assert.match(body, /release-notes\.md/, 'the line must be appended to release-notes.md');
});

test('signing secrets are mapped to job-level env (step if: reads env, not secrets)', () => {
  // GitHub does not expose the `secrets` context in step `if:` expressions —
  // only `env` — so the gated steps require these job-level env mappings to
  // exist for their `env.MACOS_* != ''` gates to resolve.
  for (const name of [
    'MACOS_CERTIFICATE_P12_BASE64',
    'MACOS_CERTIFICATE_PASSWORD',
    'MACOS_SIGNING_IDENTITY',
    'MACOS_NOTARY_APPLE_ID',
    'MACOS_NOTARY_PASSWORD',
    'MACOS_NOTARY_TEAM_ID',
  ]) {
    assert.match(
      wf,
      new RegExp(`${name}:\\s*\\$\\{\\{\\s*secrets\\.${name}\\s*\\}\\}`),
      `signing secret ${name} must be mapped to job-level env from the secrets context`,
    );
  }
});

test('codesign uses the hardened runtime + secure timestamp (both required to notarize)', () => {
  assert.match(
    wf,
    /codesign\b[^\n]*--options runtime/,
    'codesign must pass --options runtime (hardened runtime is a notarization prerequisite)',
  );
  assert.match(
    wf,
    /codesign\b[^\n]*--timestamp/,
    'codesign must pass --timestamp (secure Apple timestamp is a notarization prerequisite)',
  );
});

test('codesign step is GATED on the signing-cert secrets (absent -> skip, not fail)', () => {
  assert.match(
    wf,
    /if:\s*runner\.os == 'macOS' && env\.MACOS_CERTIFICATE_P12_BASE64 != '' && env\.MACOS_SIGNING_IDENTITY != ''/,
    'Codesign step must gate on env.MACOS_CERTIFICATE_P12_BASE64 and env.MACOS_SIGNING_IDENTITY being non-empty',
  );
});

test('notarize runs notarytool submit --wait (fails the leg on a non-Accepted status)', () => {
  assert.match(wf, /notarytool submit/, 'missing xcrun notarytool submit');
  assert.match(
    wf,
    /notarytool submit[\s\S]*?--wait/,
    'notarytool submit must use --wait so a rejected submission fails the leg instead of shipping',
  );
});

test('notarize + staple steps are GATED on the notary secrets (absent -> skip, not fail)', () => {
  const notaryGate =
    /if:\s*runner\.os == 'macOS' && env\.MACOS_NOTARY_APPLE_ID != '' && env\.MACOS_NOTARY_PASSWORD != '' && env\.MACOS_NOTARY_TEAM_ID != ''/g;
  const gates = [...wf.matchAll(notaryGate)];
  assert.equal(
    gates.length,
    2,
    `expected the notary-secret gate on BOTH the notarize and staple steps, found ${gates.length}`,
  );
});

test('notarization ticket is stapled INTO the bundle (offline Gatekeeper acceptance)', () => {
  assert.match(wf, /stapler staple/, 'missing xcrun stapler staple');
  assert.match(wf, /stapler validate/, 'missing xcrun stapler validate');
});

test('signing runs AFTER pluginval and BEFORE packaging on the macOS leg', () => {
  const pvMac = stepIndex(wf, 'Run pluginval \\(macOS\\)');
  const codesign = stepIndex(wf, 'Codesign VST3 \\(macOS\\)');
  const notarize = stepIndex(wf, 'Notarize VST3 \\(macOS\\)');
  const staple = stepIndex(wf, 'Staple notarization ticket \\(macOS\\)');
  const pkgMac = stepIndex(wf, 'Locate and package VST3 \\(macOS\\)');
  for (const [label, idx] of [
    ['pluginval', pvMac],
    ['codesign', codesign],
    ['notarize', notarize],
    ['staple', staple],
    ['package', pkgMac],
  ]) {
    assert.ok(idx >= 0, `missing macOS ${label} step`);
  }
  assert.ok(pvMac < codesign, 'codesign must run AFTER pluginval');
  assert.ok(codesign < notarize, 'notarize must run AFTER codesign (only a signed bundle can be notarized)');
  assert.ok(notarize < staple, 'staple must run AFTER notarize (it staples the notarization ticket)');
  assert.ok(
    staple < pkgMac,
    'codesign/notarize/staple must all run BEFORE packaging (else the zipped asset ships unsigned)',
  );
});

// --- S04 gate: Windows zip VST3 directory layout. The Windows packaging step
// must Compress-Archive the .vst3 bundle DIRECTORY (via $vst3.FullName) so the
// archive keeps poly_plugin.vst3/ as its top-level entry — mirroring the macOS
// leg's `ditto -c -k --keepParent`, which also roots the bundle at the zip. A
// future edit that globs the bundle contents (`-Path "$vst3.FullName/*"`) or
// switches to a flat file list would silently ship a zip that extracts loose
// files instead of poly_plugin.vst3/, breaking install with no CI signal.
// (M030 S04.) ---

test('Windows packaging locates the .vst3 as a DIRECTORY (a bundle, not a stray file)', () => {
  // A .vst3 bundle is a directory; Get-ChildItem -Directory guarantees $vst3 is
  // that directory (so $vst3.FullName below is the bundle dir, not a file).
  assert.match(
    wf,
    /Get-ChildItem[^\n]*-Directory[^\n]*-Filter \*\.vst3/,
    'Windows packaging must find the .vst3 bundle with Get-ChildItem -Directory -Filter *.vst3',
  );
});

test('Windows packaging zips the bundle DIRECTORY ($vst3.FullName), keeping poly_plugin.vst3/ at the zip root', () => {
  assert.match(
    wf,
    /Compress-Archive -Path \$vst3\.FullName -DestinationPath \$asset/,
    'Windows packaging must Compress-Archive -Path $vst3.FullName (the bundle dir) so poly_plugin.vst3/ stays the archive top-level entry (mirrors macOS ditto --keepParent)',
  );
});

test('Windows packaging does NOT glob the bundle contents (a flattened archive breaks install)', () => {
  // `-Path "$vst3.FullName/*"` (or `...\*`) would zip the bundle's CONTENTS loose
  // at the archive root instead of the poly_plugin.vst3/ directory, so extracting
  // it would NOT yield the bundle path a DAW loads. Ban that shape outright.
  assert.doesNotMatch(
    wf,
    /Compress-Archive[^\n]*\$vst3\.FullName[\\/]\*/,
    'Windows packaging must not glob $vst3.FullName/* — that flattens the archive (ships loose files, not poly_plugin.vst3/)',
  );
});

// --- gen-release-notes.mjs behaviour (runs at tag time) ---
//
// open-source-launch M005/S01 (OS28): the Release body is the version's
// "### For musicians" block and a link to the full changelog, never the
// engineering narrative below it. A version without the block fails the
// release rather than publishing 15,000 words a musician cannot use.

test('gen-release-notes fails loud on a version with no For musicians block (0.1.0 was never tagged)', () => {
  // 0.1.0's section is June's engineering notes, kept as history by M001 and
  // never tagged; tagging it must halt, not publish them.
  assert.throws(
    () => execFileSync('node', [GEN, '0.1.0'], { encoding: 'utf8', stdio: 'pipe' }),
    (err) => err.status === 1 && /For musicians/.test(String(err.stderr)),
    'expected exit 1 naming the missing For musicians block for 0.1.0',
  );
});

// open-source-launch M001/S01 (OS02): the section the next tag will publish
// must exist and describe the current tree. The tag is named from
// project(poly VERSION …), so the test reads that and asks the generator for
// it — tagging a version with no section fails loud at tag time (test below),
// but that is one push too late; this catches it on every guards run.
const MUSICIAN_HEADINGS = ['What Poly is', 'Supported hosts', 'Known issues', 'Report a problem'];
const WORD_CEILING = 400; // the owner's decision, M005-decisions.md, 2026-09-29

function cmakeVersion() {
  const cmake = readFileSync(resolve(REPO, 'CMakeLists.txt'), 'utf8');
  const m = cmake.match(/project\s*\(\s*poly[^)]*\bVERSION\s+(\d+\.\d+\.\d+)/s);
  assert.ok(m, 'CMakeLists.txt has no project(poly … VERSION x.y.z)');
  return m[1];
}

test('gen-release-notes emits the musician block for the version CMakeLists.txt declares: four headings, under the ceiling, engineering one link away', () => {
  const version = cmakeVersion();
  const out = execFileSync('node', [GEN, version], { encoding: 'utf8' }).trim();
  assert.ok(out.length > 0, `gen-release-notes produced an empty body for ${version}`);
  const words = out.split(/\s+/).length;
  assert.ok(words <= WORD_CEILING, `the release body for ${version} is ${words} words; the ceiling is ${WORD_CEILING} (OS28)`);
  for (const h of MUSICIAN_HEADINGS) {
    assert.ok(out.includes(`#### ${h}`), `the release body for ${version} has no "#### ${h}" section (OS28)`);
  }
  assert.doesNotMatch(out, /^### /m, 'the release body must not contain an H3 — that is the engineering section leaking in');
  assert.doesNotMatch(out, /\(open-source-launch M\d/, 'the release body carries an engineering entry (the milestone tail)');
  assert.ok(
    out.endsWith(`Full changelog: https://github.com/JimAKennedy/poly/blob/v${version}/CHANGELOG.md`),
    'the release body must end with the link to the full changelog at the tag',
  );
});

// OS29: the two things that decide whether a broken setup is the user's
// mistake or Poly's — which hosts are supported, and what is known to be
// wrong — with the known-issue label query so a future issue joins the list
// without editing prose.
test('the musician block names the supported hosts and lists the known issues with the label query', () => {
  const out = execFileSync('node', [GEN, cmakeVersion()], { encoding: 'utf8' });
  const section = (name) => {
    const start = out.indexOf(`#### ${name}`);
    assert.notEqual(start, -1, `no "#### ${name}" section`);
    const rest = out.slice(start + name.length + 5);
    const next = rest.indexOf('\n#### ');
    return next === -1 ? rest : rest.slice(0, next);
  };
  const hosts = section('Supported hosts');
  for (const word of ['Cubase', 'macOS', 'Windows']) {
    assert.ok(hosts.includes(word), `Supported hosts does not mention ${word} (OS29)`);
  }
  const known = section('Known issues');
  const items = known.split('\n').filter((l) => /^- /.test(l.trim()));
  assert.ok(items.length >= 3, `Known issues lists ${items.length} item(s); at least three are expected (OS29)`);
  assert.ok(
    known.includes('issues?q=is%3Aissue+is%3Aopen+label%3Aknown-issue'),
    'Known issues does not link the open issues carrying the known-issue label (OS29)',
  );
});

// --- OS32 (open-source-launch M006/S01): a suffixed tag is a pre-release ---

test('a hyphen-suffixed tag publishes as a pre-release (OS32)', () => {
  assert.match(
    wf,
    /prerelease:\s*\$\{\{\s*contains\(github\.ref_name,\s*'-'\)\s*\}\}/,
    "the publish step must set prerelease from the tag: contains(github.ref_name, '-') — a release-candidate tag must not land as the latest stable version",
  );
});

test('gen-release-notes maps a pre-release version to its base section and links the full tag (OS32)', () => {
  const version = cmakeVersion();
  const base = execFileSync('node', [GEN, version], { encoding: 'utf8' }).trim();
  const rc = execFileSync('node', [GEN, `${version}-rc.1`], { encoding: 'utf8' }).trim();
  const link = (v) => `Full changelog: https://github.com/JimAKennedy/poly/blob/v${v}/CHANGELOG.md`;
  assert.ok(base.endsWith(link(version)));
  assert.ok(rc.endsWith(link(`${version}-rc.1`)), 'the pre-release body must link the changelog at the full tag');
  assert.equal(rc.slice(0, -link(`${version}-rc.1`).length), base.slice(0, -link(version).length), 'the pre-release body must be the base version\'s musician block');
});

test('gen-release-notes fails loud (exit 1) on a missing CHANGELOG section', () => {
  // A mistagged/undocumented version must halt the release, not publish an empty body.
  assert.throws(
    () => execFileSync('node', [GEN, '99.99.99'], { encoding: 'utf8', stdio: 'pipe' }),
    (err) => err.status === 1,
    'expected exit 1 for an absent CHANGELOG section',
  );
});

test('gen-release-notes rejects a missing version argument (exit 2)', () => {
  assert.throws(
    () => execFileSync('node', [GEN], { encoding: 'utf8', stdio: 'pipe' }),
    (err) => err.status === 2,
    'expected exit 2 when no version argument is given',
  );
});

// --- open-source-launch M007/S01 (OS35): the macOS leg also builds the
// installer package, tests it by installing and removing it on its own fresh
// runner, and the release publishes it beside the zip with the same checksum
// and provenance every zip gets. The package step comes after the signing gate
// (an unsigned build still cannot ship quietly) and after the zip, and before
// the upload; the test step follows the build. Unsigned until M007/S02. ---

function stepBody(src, name) {
  const start = src.search(new RegExp(`^\\s*-\\s*name:\\s*${name}\\s*$`, 'm'));
  if (start < 0) return '';
  const next = src.indexOf('\n      - ', start + 1);
  return src.slice(start, next < 0 ? undefined : next);
}

test('the macOS leg builds the installer package from the located bundle and the tag (OS35)', () => {
  const body = stepBody(wf, 'Build installer package \\(macOS\\)');
  assert.ok(body, 'no "Build installer package (macOS)" step');
  assert.match(body, /if:\s*runner\.os == 'macOS'/, 'the package step must be macOS-only');
  assert.match(body, /bash scripts\/packaging\/build-macos-pkg\.sh\s+"\$VST3_PATH"\s+"\$VERSION"\s+"poly-\$\{GITHUB_REF_NAME\}-\$\{\{ matrix\.asset \}\}\.pkg"/,
    'the package step must pass the located bundle, the tag version and the poly-<tag>-<asset>.pkg name');
  assert.match(body, /VERSION="\$\{GITHUB_REF_NAME#v\}"/, 'the version must come from the tag, as the release job derives it');
});

test('the package is built after the signing gate and the zip, tested, then uploaded (OS35)', () => {
  const gate = wf.indexOf('- name: Require signing or an explicit allowance');
  const zip = stepIndex(wf, 'Locate and package VST3 \\(macOS\\)');
  const build = stepIndex(wf, 'Build installer package \\(macOS\\)');
  const testPkg = stepIndex(wf, 'Test installer package \\(macOS\\)');
  const upload = stepIndex(wf, 'Upload release asset');
  assert.ok(gate >= 0 && zip >= 0 && build >= 0 && testPkg >= 0 && upload >= 0, 'a step is missing');
  assert.ok(gate < build, 'the package must be built after the signing gate, so an unsigned package cannot ship quietly');
  assert.ok(zip < build, 'the package is built after the zip, beside it');
  assert.ok(build < testPkg && testPkg < upload, 'build, then install-and-remove test, then upload');
  const t = stepBody(wf, 'Test installer package \\(macOS\\)');
  assert.match(t, /bash scripts\/packaging\/test-macos-pkg\.sh\s+"poly-\$\{GITHUB_REF_NAME\}-\$\{\{ matrix\.asset \}\}\.pkg"/, 'the test step must install the package the build step wrote');
});

test('the release publishes the package with checksums and provenance, like every zip (OS35)', () => {
  const upload = stepBody(wf, 'Upload release asset');
  assert.match(upload, /poly-\*\.pkg/, 'the leg must upload the package');
  const rel = wf.slice(wf.indexOf('\n  release:'));
  assert.match(rel, /sha256sum[^\n]*\*\.pkg[^\n]*>\s*SHA256SUMS/, 'SHA256SUMS must cover the package');
  assert.match(rel, /subject-path:[\s\S]*?dist\/\*\.pkg/, 'the provenance attestation must cover the package');
  assert.match(rel, /files:[\s\S]*?dist\/\*\.pkg/, 'the Release must publish the package');
});

// --- open-source-launch M008/S01 (OS37): the Windows leg also builds the MSI,
// tests it by installing and uninstalling it on its own fresh runner, and the
// release publishes it beside the zip with the same checksum and provenance.
// After the Windows signing gate and the Windows zip, before the upload. The
// release ships it unsigned until M008/S02, so the test runs without the CI
// job's -SelfSign. ---

test('the Windows leg builds the MSI from the located bundle and the tag (OS37)', () => {
  const body = stepBody(wf, 'Build installer package \\(Windows\\)');
  assert.ok(body, 'no "Build installer package (Windows)" step');
  assert.match(body, /if:\s*runner\.os == 'Windows'/, 'the MSI step must be Windows-only');
  assert.match(body, /pwsh scripts\/packaging\/build-windows-msi\.ps1 -Bundle \$vst3\.FullName -Version \$version -Out "poly-\$env:GITHUB_REF_NAME-\$\{\{ matrix\.asset \}\}\.msi"/,
    'the MSI step must pass the located bundle, the tag version and the poly-<tag>-<asset>.msi name');
  assert.match(body, /\$version = \$env:GITHUB_REF_NAME -replace '\^v', ''/, 'the version must come from the tag');
});

test('the MSI is built after the Windows signing gate and zip, tested, then uploaded (OS37)', () => {
  const macGate = wf.indexOf('- name: Require signing or an explicit allowance');
  const winGate = wf.indexOf('- name: Require signing or an explicit allowance', macGate + 1);
  const zip = stepIndex(wf, 'Locate and package VST3 \\(Windows\\)');
  const build = stepIndex(wf, 'Build installer package \\(Windows\\)');
  const testMsi = stepIndex(wf, 'Test installer package \\(Windows\\)');
  const upload = stepIndex(wf, 'Upload release asset');
  assert.ok(winGate > macGate && zip >= 0 && build >= 0 && testMsi >= 0 && upload >= 0, 'a step is missing');
  assert.ok(winGate < build, 'the MSI must be built after the Windows signing gate');
  assert.ok(zip < build, 'the MSI is built after the zip, beside it');
  assert.ok(build < testMsi && testMsi < upload, 'build, then install-and-uninstall test, then upload');
  const t = stepBody(wf, 'Test installer package \\(Windows\\)');
  assert.match(t, /pwsh scripts\/packaging\/test-windows-msi\.ps1 -Msi "poly-\$env:GITHUB_REF_NAME-\$\{\{ matrix\.asset \}\}\.msi"/, 'the test step must install the MSI the build step wrote');
  assert.doesNotMatch(t, /-SelfSign/, 'the release ships the MSI unsigned until S02; the self-signed sign is a CI proof only');
});

test('the release publishes the MSI with checksums and provenance, like every zip (OS37)', () => {
  const upload = stepBody(wf, 'Upload release asset');
  assert.match(upload, /poly-\*\.msi/, 'the leg must upload the MSI');
  const rel = wf.slice(wf.indexOf('\n  release:'));
  assert.match(rel, /sha256sum[^\n]*\*\.msi[^\n]*>\s*SHA256SUMS/, 'SHA256SUMS must cover the MSI');
  assert.match(rel, /subject-path:[\s\S]*?dist\/\*\.msi/, 'the provenance attestation must cover the MSI');
  assert.match(rel, /files:[\s\S]*?dist\/\*\.msi/, 'the Release must publish the MSI');
});
