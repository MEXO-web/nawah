/**
 * Engine Architect Pro - the audit half, ported for this engine.
 *
 * The pack ships a Three.js class that walks a scene graph. This engine has no
 * scene graph in JS: the scene is C++ and what it holds is a list of placed
 * nodes with world boxes (tools/scene-manifest.py dumps exactly that). So the
 * rules, the findings, the snapshot and the gate are the pack's; the objects
 * they read are plain {name, box} records, and nothing here needs THREE.
 *
 * Four corrections to the pack, all of them his:
 *
 * 1. Failing open. Empty providers used to mean "zero findings", which reads as
 *    a clean scene. Now every provider that returns nothing is reported as
 *    "no data" for that category and the run is never called clean.
 * 2. fixGrass no longer sinks the grass 0.3 m. Lowering it hides the
 *    intersection instead of fixing it, and it shows as short grass. Clipping
 *    the mesh would wreck its UVs. It scales the grass down about its own
 *    centre until it clears the road and the pavement, which is the third way
 *    he named.
 * 3. The gate is part of the rollback condition: if the scene gate fails after
 *    a fix, the snapshot is restored even when the audit count went down.
 * 4. A vehicle that is over no road at all is a finding. The pack only asked
 *    whether a vehicle sat on a pavement.
 */

export const BENCHMARK_PROFILES = {
  gta_urban_ref: {
    name: 'GTA-Style Urban Reference (Geometry & Layout Rules)',
    gridMeters: 1,
    maxBuildingGroundDelta: 0.05,
    maxVehicleGroundDelta: 0.08,
    requireSidewalkForPedestrians: true,
    roadPriorityOverGrass: true,
  },
};

const box = (b) => ({ min: b.min || b[0], max: b.max || b[1] });

function intersects(a, b) {
  const A = box(a), B = box(b);
  return A.min[0] <= B.max[0] && A.max[0] >= B.min[0] &&
         A.min[1] <= B.max[1] && A.max[1] >= B.min[1] &&
         A.min[2] <= B.max[2] && A.max[2] >= B.min[2];
}

/** Footprint overlap only: a car above a road is on it, whatever the heights. */
function overlapsXZ(a, b) {
  const A = box(a), B = box(b);
  return A.min[0] <= B.max[0] && A.max[0] >= B.min[0] &&
         A.min[2] <= B.max[2] && A.max[2] >= B.min[2];
}

export class EngineArchitectPro {
  constructor(options = {}) {
    const { profile = 'gta_urban_ref', providers = {}, container = null } = options;
    this.profile = BENCHMARK_PROFILES[profile] || BENCHMARK_PROFILES.gta_urban_ref;
    this.providers = {
      getRoads: providers.getRoads || (() => []),
      getSidewalks: providers.getSidewalks || (() => []),
      getGrassMeshes: providers.getGrassMeshes || (() => []),
      getBuildings: providers.getBuildings || (() => []),
      getVehicles: providers.getVehicles || (() => []),
      getPedestrians: providers.getPedestrians || (() => []),
      sampleGroundY: providers.sampleGroundY || (() => null),
      scaleObject: providers.scaleObject || null,
      applySnapshot: providers.applySnapshot || null,
    };
    this.snapshots = [];
    this.auditLogs = [];
    this.ui = null;
    if (container) this.mount(container);
  }

  auditScene(label = 'audit') {
    const p = this.profile;
    const sources = {
      grass: this.providers.getGrassMeshes(),
      buildings: this.providers.getBuildings(),
      vehicles: this.providers.getVehicles(),
      pedestrians: this.providers.getPedestrians(),
    };
    const roads = this.providers.getRoads();
    const sidewalks = this.providers.getSidewalks();

    const report = {
      timestamp: new Date().toISOString(),
      label,
      profile: p.name,
      dataStatus: {},
      summary: { grass: 0, buildings: 0, vehicles: 0, pedestrians: 0, total: 0 },
      findings: { grass: [], buildings: [], vehicles: [], pedestrians: [] },
    };

    // Correction 1: a category with nothing to look at is "no data", never clean.
    const noData = [];
    for (const [key, list] of Object.entries(sources)) {
      report.dataStatus[key] = list.length ? 'measured' : 'no_data';
      if (!list.length) noData.push(key);
    }
    report.dataStatus.roads = roads.length ? 'measured' : 'no_data';
    report.dataStatus.sidewalks = sidewalks.length ? 'measured' : 'no_data';
    if (!roads.length) noData.push('roads');
    if (!sidewalks.length) noData.push('sidewalks');
    report.noData = noData;

    for (const g of sources.grass) {
      const reasons = [];
      if (sidewalks.some((sw) => intersects(g.box, sw.box))) reasons.push('grass_overlaps_sidewalk');
      if (roads.some((r) => intersects(g.box, r.box))) reasons.push('grass_overlaps_road');
      if (reasons.length) report.findings.grass.push({ id: g.name, reasons, severity: 'high' });
    }

    for (const b of sources.buildings) {
      const groundY = this.providers.sampleGroundY(b.position[0], b.position[2]);
      const reasons = [];
      if (groundY === null || groundY === undefined) {
        reasons.push('ground_unknown');
      } else if (Math.abs(box(b.box).min[1] - groundY) > p.maxBuildingGroundDelta) {
        reasons.push('building_floating_or_sunk');
      }
      if (Math.abs(b.position[0] % p.gridMeters) > 0.05 || Math.abs(b.position[2] % p.gridMeters) > 0.05) {
        reasons.push('off_grid_1m');
      }
      if (sidewalks.some((sw) => intersects(b.box, sw.box))) reasons.push('building_intersects_sidewalk');
      if (roads.some((r) => intersects(b.box, r.box))) reasons.push('building_intersects_road');
      if (reasons.length) report.findings.buildings.push({ id: b.name, reasons, severity: 'high' });
    }

    for (const v of sources.vehicles) {
      const groundY = this.providers.sampleGroundY(v.position[0], v.position[2]);
      const reasons = [];
      if (groundY === null || groundY === undefined) {
        reasons.push('ground_unknown');
      } else if (Math.abs(box(v.box).min[1] - groundY) > p.maxVehicleGroundDelta) {
        reasons.push('vehicle_not_on_ground');
      }
      if (sidewalks.some((sw) => intersects(v.box, sw.box))) reasons.push('vehicle_on_sidewalk');
      // Correction 4: the pack never asked this.
      if (roads.length && !roads.some((r) => overlapsXZ(v.box, r.box))) reasons.push('vehicle_over_no_road');
      if (reasons.length) report.findings.vehicles.push({ id: v.name, reasons, severity: 'medium' });
    }

    if (p.requireSidewalkForPedestrians) {
      for (const ped of sources.pedestrians) {
        const onSidewalk = sidewalks.some((sw) => intersects(ped.box, sw.box));
        if (!onSidewalk) {
          report.findings.pedestrians.push({
            id: ped.name,
            reasons: ['pedestrian_outside_sidewalk'],
            severity: 'medium',
          });
        }
      }
    }

    report.summary.grass = report.findings.grass.length;
    report.summary.buildings = report.findings.buildings.length;
    report.summary.vehicles = report.findings.vehicles.length;
    report.summary.pedestrians = report.findings.pedestrians.length;
    report.summary.total = report.summary.grass + report.summary.buildings +
                           report.summary.vehicles + report.summary.pedestrians;
    report.clean = report.summary.total === 0 && noData.length === 0;

    this.auditLogs.push(report);
    if (this.auditLogs.length > 50) this.auditLogs.shift();
    return report;
  }

  takeSnapshot(label = 'snap') {
    const snap = {
      id: `${label}_${this.auditLogs.length}`,
      nodes: this.providers.getGrassMeshes().concat(this.providers.getBuildings(), this.providers.getVehicles())
        .map((n) => ({ name: n.name, position: [...n.position], scale: n.scale ?? 1, box: n.box })),
    };
    this.snapshots.push(snap);
    if (this.snapshots.length > 20) this.snapshots.shift();
    return snap.id;
  }

  undoLastSnapshot() {
    const snap = this.snapshots.pop();
    if (!snap) return false;
    if (this.providers.applySnapshot) this.providers.applySnapshot(snap);
    return true;
  }

  /**
   * Correction 3: the gate joins the rollback condition. `gateRun` returns
   * {ok:boolean}; a failing gate restores the snapshot even when the audit
   * count improved, because the audit counts geometry and the gate counts what
   * the frame actually looks like.
   */
  runPipelineWithGate(actions = ['fix_grass', 'fix_buildings', 'fix_vehicles', 'fix_pedestrians'], gateRun = null) {
    const before = this.auditScene('before_pipeline');
    const snapId = this.takeSnapshot('pipeline_gate');
    const executed = {};
    for (const act of actions) {
      if (act === 'fix_grass') executed.fix_grass = this.fixGrass();
      if (act === 'fix_buildings') executed.fix_buildings = this.fixBuildings();
      if (act === 'fix_vehicles') executed.fix_vehicles = this.fixVehicles();
      if (act === 'fix_pedestrians') executed.fix_pedestrians = this.fixPedestrians();
    }
    const after = this.auditScene('after_pipeline');
    const gate = gateRun ? gateRun() : null;
    const auditWorse = after.summary.total > before.summary.total;
    const gateFailed = gate !== null && gate.ok === false;
    const rolledBack = auditWorse || gateFailed;
    if (rolledBack) this.undoLastSnapshot();
    return {
      snapshotId: snapId,
      before: before.summary,
      after: rolledBack ? before.summary : after.summary,
      gate,
      executed,
      rolledBack,
      rolledBackBecause: auditWorse ? 'audit_count_worse' : (gateFailed ? 'gate_failed' : null),
    };
  }

  /**
   * Correction 2: shrink, do not sink. The grass keeps its own height and its
   * own UVs; it is scaled about its centre until its box clears every road and
   * pavement box it was intersecting.
   */
  fixGrass() {
    const grass = this.providers.getGrassMeshes();
    const obstacles = this.providers.getRoads().concat(this.providers.getSidewalks());
    let count = 0;
    for (const g of grass) {
      if (!obstacles.some((o) => intersects(g.box, o.box))) continue;
      let lo = 0.0, hi = 1.0, best = null;
      for (let i = 0; i < 24; i++) {
        const mid = (lo + hi) / 2;
        const shrunk = this._scaledBox(g.box, mid);
        if (obstacles.some((o) => intersects(shrunk, o.box))) lo = mid;
        else { best = mid; hi = mid; }
      }
      if (best === null) continue;
      if (this.providers.scaleObject) this.providers.scaleObject(g, best);
      g.scale = (g.scale ?? 1) * best;
      g.box = this._scaledBox(g.box, best);
      g.fix = 'scaled_to_fit';
      g.fixScale = best;
      count++;
    }
    return count;
  }

  _scaledBox(b, s) {
    const B = box(b);
    const c = [(B.min[0] + B.max[0]) / 2, (B.min[1] + B.max[1]) / 2, (B.min[2] + B.max[2]) / 2];
    const h = [(B.max[0] - B.min[0]) / 2 * s, (B.max[1] - B.min[1]) / 2 * s, (B.max[2] - B.min[2]) / 2 * s];
    return { min: [c[0] - h[0], c[1] - h[1], c[2] - h[2]], max: [c[0] + h[0], c[1] + h[1], c[2] + h[2]] };
  }

  fixBuildings() {
    const grid = this.profile.gridMeters;
    let count = 0;
    for (const b of this.providers.getBuildings()) {
      const dx = Math.round(b.position[0] / grid) * grid - b.position[0];
      const dz = Math.round(b.position[2] / grid) * grid - b.position[2];
      b.position[0] += dx; b.position[2] += dz;
      b.box = { min: [b.box.min[0] + dx, b.box.min[1], b.box.min[2] + dz],
                max: [b.box.max[0] + dx, b.box.max[1], b.box.max[2] + dz] };
      const groundY = this.providers.sampleGroundY(b.position[0], b.position[2]);
      if (groundY !== null && groundY !== undefined) {
        const dy = groundY - b.box.min[1];
        b.position[1] += dy;
        b.box = { min: [b.box.min[0], b.box.min[1] + dy, b.box.min[2]],
                  max: [b.box.max[0], b.box.max[1] + dy, b.box.max[2]] };
      }
      count++;
    }
    return count;
  }

  fixVehicles() {
    let count = 0;
    for (const v of this.providers.getVehicles()) {
      const groundY = this.providers.sampleGroundY(v.position[0], v.position[2]);
      if (groundY !== null && groundY !== undefined) {
        const dy = groundY - v.box.min[1];
        v.position[1] += dy;
        v.box = { min: [v.box.min[0], v.box.min[1] + dy, v.box.min[2]],
                  max: [v.box.max[0], v.box.max[1] + dy, v.box.max[2]] };
      }
      count++;
    }
    return count;
  }

  fixPedestrians() {
    const sidewalks = this.providers.getSidewalks();
    let count = 0;
    for (const ped of this.providers.getPedestrians()) {
      if (!sidewalks.length) continue;
      let best = sidewalks[0], bestDist = Infinity;
      for (const sw of sidewalks) {
        const c = [(sw.box.min[0] + sw.box.max[0]) / 2, (sw.box.min[2] + sw.box.max[2]) / 2];
        const d = (ped.position[0] - c[0]) ** 2 + (ped.position[2] - c[2]) ** 2;
        if (d < bestDist) { bestDist = d; best = sw; }
      }
      const clamp = (v, lo, hi) => Math.min(Math.max(v, lo + 0.5), hi - 0.5);
      ped.position[0] = clamp(ped.position[0], best.box.min[0], best.box.max[0]);
      ped.position[2] = clamp(ped.position[2], best.box.min[2], best.box.max[2]);
      const groundY = this.providers.sampleGroundY(ped.position[0], ped.position[2]);
      if (groundY !== null && groundY !== undefined) ped.position[1] = groundY;
      count++;
    }
    return count;
  }

  exportAuditJSON() {
    return JSON.stringify({ profile: this.profile, logs: this.auditLogs }, null, 2);
  }

  mount() {
    // The pack's floating panel is browser UI; this engine's shell owns its own
    // chrome, so the panel is not ported. The audit runs headless.
    this.ui = null;
  }
}
