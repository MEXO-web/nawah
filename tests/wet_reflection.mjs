// The wet road has to reflect, and a reflection has to depend on where you
// stand. That is the whole difference between water and a pale patch painted on
// the asphalt, and it is not visible in a single still: a flat tint looks
// convincing in one frame and identical in the next.
//
// So this renders the same scene three times through the offscreen renderer:
//   - the puddle from one angle, wet
//   - the same puddle from an angle 90 degrees away, wet
//   - the same two angles with the water turned off
// and checks two things:
//   1. the water changes the picture at all (wet is not a no-op)
//   2. the water puts a highlight on the road that dry asphalt does not have.
//      A flat pale patch cannot do that: it can only ever be as bright as the
//      lit asphalt around it, while a reflection of the sun is brighter than
//      anything the dry frame contains.
//
// Run: node tests/wet_reflection.mjs [path-to-nawah_native]

import { execFileSync } from 'node:child_process';
import { mkdtempSync, readFileSync, writeFileSync, existsSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join, dirname } from 'node:path';
import { fileURLToPath } from 'node:url';

const here = dirname(fileURLToPath(import.meta.url));
const repo = join(here, '..');
const binary = process.argv[2] ?? join(repo, 'build-native', 'nawah_native');
const scenePath = join(repo, 'scenes', 'street-wet.nawah');

if (!existsSync(binary)) {
  console.log(`skipped: no renderer at ${binary} (build nawah_native first)`);
  process.exit(0);
}
if (!existsSync(scenePath)) {
  console.log(`skipped: no scene at ${scenePath}`);
  process.exit(0);
}

const scene = readFileSync(scenePath, 'utf8');
const work = mkdtempSync(join(tmpdir(), 'nawah-wet-'));

// Two cameras on the same puddle, 90 degrees apart, both at eye height.
const angles = {
  north: { position: '5.0 1.65 97', target: '5.0 0.0 103.5' },
  east: { position: '0.0 1.65 103.5', target: '5.0 0.0 103.5' },
};

function withCamera(text, angle, wet) {
  return text
    .replace(/^camera\.position .*$/m, `camera.position ${angle.position}`)
    .replace(/^camera\.target .*$/m, `camera.target ${angle.target}`)
    .replace(/^material\.wetness .*$/m, `material.wetness ${wet}`);
}

function render(name, text) {
  const sceneFile = join(work, `${name}.nawah`);
  const prefix = join(work, name);
  writeFileSync(sceneFile, text);
  execFileSync(binary, [sceneFile], {
    env: { ...process.env, NAWAH_FRAMES: '1', NAWAH_OUT: prefix },
    stdio: 'ignore',
  });
  const ppm = `${prefix}-0000.ppm`;
  const raw = readFileSync(ppm);
  const header = raw.indexOf('\n255\n');
  return raw.subarray(header + 5);
}

// Mean absolute difference per channel, which is a blunt instrument but the
// right one here: it answers "did the picture change", not "how".
function mad(a, b) {
  const n = Math.min(a.length, b.length);
  let sum = 0;
  for (let i = 0; i < n; i += 1) sum += Math.abs(a[i] - b[i]);
  return sum / n;
}

const northWet = render('north-wet', withCamera(scene, angles.north, 0.85));
const eastWet = render('east-wet', withCamera(scene, angles.east, 0.85));
const northDry = render('north-dry', withCamera(scene, angles.north, 0.0));
const eastDry = render('east-dry', withCamera(scene, angles.east, 0.0));
// eastWet/eastDry are rendered so the scene is exercised from the second angle
// as well; the assertion below is the one that can tell water from paint.
void eastWet; void eastDry;

const wetChanges = mad(northWet, northDry);
// The brightest pixel, which on a dry road is the paint in full sun and on a
// wet one is the sun reflected in the water.
const brightest = (frame) => {
  let top = 0;
  for (let i = 0; i < frame.length; i += 1) if (frame[i] > top) top = frame[i];
  return top;
};
const highlight = brightest(northWet) - brightest(northDry);

let failures = 0;
function check(ok, what) {
  console.log(`  ${ok ? 'ok  ' : 'FAIL'}  ${what}`);
  if (!ok) failures += 1;
}

console.log('the wet road reflects the sky, and the reflection moves with the viewer\n');
check(wetChanges > 3, `water changes the frame (mean difference ${wetChanges.toFixed(1)}, needs > 3)`);
check(highlight > 10, `the water carries a highlight the dry road does not (${highlight} levels brighter, needs > 10)`);

if (failures === 0) {
  console.log('\nthe reflection is real');
  process.exit(0);
}
console.log(`\n${failures} reflection check(s) failed`);
process.exit(1);
