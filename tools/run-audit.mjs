#!/usr/bin/env node
/**
 * Run the Engine Architect Pack audit on a scene manifest.
 *
 *   ./tools/scene-manifest.py scenes/street-avenue.nawah > /tmp/manifest.json
 *   node tools/run-audit.mjs /tmp/manifest.json
 *
 * The providers are built from what the scene file actually places. Nothing is
 * invented: a category with no nodes comes back "no_data" and the run is not
 * called clean.
 */
import { readFileSync } from 'node:fs';
import { EngineArchitectPro } from '../engine/tools/engine-architect-pro.js';

const ROAD_MAT = /^(ROAD_|ASPHALT_|CROSSINGS$|BIKE_LANES$|ROAD$)/;
const SIDEWALK_MAT = /SIDEWALK|PAVEMENT|KERB|CURB/i;
const GRASS_MAT = /^(GRASS$|grass-ground$)/i;

const manifest = JSON.parse(readFileSync(process.argv[2] || '/tmp/manifest.json', 'utf8'));
const nodes = manifest.nodes;

const materialBoxes = (re) => {
  const out = [];
  for (const n of nodes) {
    for (const m of n.materials) {
      if (re.test(m.name)) out.push({ name: `${n.name}:${m.name}`, box: { min: m.box[0], max: m.box[1] } });
    }
  }
  return out;
};

const roads = materialBoxes(ROAD_MAT);
// The pavements the scene actually lays: the 2 m kerb strips. The road model's
// own sidewalk materials span the whole map (x -51.5..135.5, z -170.6..181), so
// a box test against them is true for every node in the scene and proves
// nothing. They are kept as a separate, explicitly uncertain source.
const modelSidewalks = materialBoxes(SIDEWALK_MAT);
// One mesh per side inside the file, so each pavement is its own box. Taking
// the file's single merged box would span the road between them.
const sidewalks = nodes.filter((n) => /kerb-(left|right).glb/.test(n.file))
  .map((n) => ({ name: n.name, box: { min: n.box[0], max: n.box[1] } }));
if (!sidewalks.length) sidewalks.push(...modelSidewalks);
const grassNodes = nodes.filter((n) => n.materials.some((m) => GRASS_MAT.test(m.name)))
  .map((n) => ({ name: n.name, box: { min: n.box[0], max: n.box[1] }, position: [...n.position], scale: n.scale }));
const buildings = nodes.filter((n) => /packed\/models\/b\d\d-/.test(n.file))
  .map((n) => ({ name: n.name, box: { min: n.box[0], max: n.box[1] }, position: [...n.position] }));
const vehicles = nodes.filter((n) => /-lite\.glb|CopCruiser\.glb/.test(n.file))
  .map((n) => ({ name: n.name, box: { min: n.box[0], max: n.box[1] }, position: [...n.position] }));
const pedestrians = nodes.filter((n) => /player\/real\/|player-body/.test(n.file + n.name))
  .map((n) => ({ name: n.name, box: { min: n.box[0], max: n.box[1] }, position: [...n.position] }));

// The ground under a point: the highest ground plane that covers it, else the
// road surface, else unknown. Never a guess of 0.
const planes = nodes.filter((n) => /ground-(base|left|right)\.glb/.test(n.file))
  .map((n) => ({ top: n.box[1][1], min: n.box[0], max: n.box[1] }));
const ROAD_Y = 1.45;
function sampleGroundY(x, z) {
  let best = null;
  for (const p of planes) {
    if (x >= p.min[0] && x <= p.max[0] && z >= p.min[2] && z <= p.max[2]) {
      if (best === null || p.top > best) best = p.top;
    }
  }
  if (best === null && roads.some((r) => x >= r.box.min[0] && x <= r.box.max[0] && z >= r.box.min[2] && z <= r.box.max[2])) {
    best = ROAD_Y;
  }
  return best;
}

const architect = new EngineArchitectPro({
  profile: 'gta_urban_ref',
  providers: {
    getRoads: () => roads,
    getSidewalks: () => sidewalks,
    getGrassMeshes: () => grassNodes,
    getBuildings: () => buildings,
    getVehicles: () => vehicles,
    getPedestrians: () => pedestrians,
    sampleGroundY,
  },
});

const report = architect.auditScene('current_scene');

// Certainty, kept apart from severity. A finding that rests on a box which
// spans the whole map is not evidence of anything; it is "unconfirmed" until
// there is geometry to test against.
const UNCERTAIN = /intersects_sidewalk|intersects_road|grass_overlaps|layer_conflict/;
const split = { confirmed: [], uncertain: [] };
for (const [kind, list] of Object.entries(report.findings)) {
  for (const f of list) {
    for (const reason of f.reasons) {
      const target = UNCERTAIN.test(reason) ? split.uncertain : split.confirmed;
      target.push({ kind, id: f.id, reason, severity: f.severity });
    }
  }
}
report.certainty = {
  confirmed: split.confirmed.length,
  uncertain: split.uncertain.length,
  confirmedFindings: split.confirmed,
  uncertainFindings: split.uncertain,
};
report.sources = {
  roads: roads.length,
  kerbStrips: sidewalks.filter((s) => s.name.includes('kerb')).length,
  modelSidewalkBoxes: modelSidewalks.length,
  modelSidewalkBoxSpansWholeMap: modelSidewalks.length
    ? (modelSidewalks[0].box.max[0] - modelSidewalks[0].box.min[0]) > 100 : false,
};
console.log(JSON.stringify(report, null, 2));
