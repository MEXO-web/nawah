/**
 * Engine Architect Pro - the audit half, on this engine's terms.
 *
 * The pack ships a Three.js class that walks a scene graph. This engine has no
 * scene graph in JS: the scene is C++ and what it holds is a list of placed
 * nodes with world boxes (tools/scene-manifest.py dumps exactly that). So the
 * rules, the findings, the snapshot and the gate are the pack's; the objects
 * they read are plain {name, box, position} records and nothing here needs THREE.
 *
 * Every place the pack could answer when it had no right to is now a refusal
 * that says why, and every answer carries how sure it is. The defects each fix
 * addresses are numbered as in docs/engine-architect-pack-defects.md.
 */

export const BENCHMARK_PROFILES = {
  gta_urban_ref: {
    name: 'GTA-Style Urban Reference (Geometry & Layout Rules)',
    gridMeters: 1,
    maxBuildingGroundDelta: 0.05,
    maxVehicleGroundDelta: 0.08,
    requireSidewalkForPedestrians: true,
    roadPriorityOverGrass: true,
    // #13: these were declared in both profiles and read by nothing.
    assetRules: { originMinX: true, originYZero: true, frontFacadeZZero: true },
  },
};

const SEVERITY_WEIGHT = { high: 3, medium: 2, low: 1, unconfirmed: 0 };

const toBox = (b) => (b == null ? null : (b.min && b.max ? { min: b.min, max: b.max } : { min: b[0], max: b[1] }));

function intersects(a, b) {
  const A = toBox(a), B = toBox(b);
  if (!A || !B) return null; // #12: unmeasurable, never a silent false
  return A.min[0] <= B.max[0] && A.max[0] >= B.min[0] &&
         A.min[1] <= B.max[1] && A.max[1] >= B.min[1] &&
         A.min[2] <= B.max[2] && A.max[2] >= B.min[2];
}

function overlapsXZ(a, b) {
  const A = toBox(a), B = toBox(b);
  if (!A || !B) return null;
  return A.min[0] <= B.max[0] && A.max[0] >= B.min[0] &&
         A.min[2] <= B.max[2] && A.max[2] >= B.min[2];
}

function boxSpan(b) {
  const B = toBox(b);
  if (!B) return null;
  return Math.max(B.max[0] - B.min[0], B.max[2] - B.min[2]);
}

function boxCenter(b) {
  const B = toBox(b);
  if (!B) return null;
  return [(B.min[0] + B.max[0]) / 2, (B.min[1] + B.max[1]) / 2, (B.min[2] + B.max[2]) / 2];
}

function shifted(b, dx, dy, dz) {
  const B = toBox(b);
  if (!B) return null;
  return {
    min: [B.min[0] + dx, B.min[1] + dy, B.min[2] + dz],
    max: [B.max[0] + dx, B.max[1] + dy, B.max[2] + dz],
  };
}

export class EngineArchitectPro {
  constructor(options = {}) {
    const { profile = 'gta_urban_ref', providers = {}, renderer = null, container = null, maxSpanForCertainty = 60 } = options;
    this.profile = BENCHMARK_PROFILES[profile] || BENCHMARK_PROFILES.gta_urban_ref;
    // #2: unknown ground is null, never 0.
    this.providers = {
      getRoads: providers.getRoads || (() => []),
      getSidewalks: providers.getSidewalks || (() => []),
      getGrassMeshes: providers.getGrassMeshes || (() => []),
      getBuildings: providers.getBuildings || (() => []),
      getVehicles: providers.getVehicles || (() => []),
      getPedestrians: providers.getPedestrians || (() => []),
      sampleGroundY: providers.sampleGroundY || (() => null),
      scaleObject: providers.scaleObject || null,
      projectVehicleToLane: providers.projectVehicleToLane || null,
      applySnapshot: providers.applySnapshot || null,
    };
    this.renderer = renderer; // { render, capture, renderToTarget, getCameraState, setCameraState }
    this.maxSpanForCertainty = maxSpanForCertainty;
    this.snapshots = [];
    this.auditLogs = [];
    this.ui = null;
    if (container) this.mount(container);
  }

  // ---------------------------------------------------------------- audit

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
      confirmed: 0,
      unconfirmed: 0,
      findings: { grass: [], buildings: [], vehicles: [], pedestrians: [] },
    };

    // #1: a category with nothing to look at is "no data", and the run is never
    // called clean while one is.
    const noData = [];
    for (const [key, list] of Object.entries(sources)) {
      report.dataStatus[key] = Array.isArray(list) && list.length ? 'measured' : 'no_data';
      if (!report.dataStatus[key].startsWith('measured')) noData.push(key);
    }
    report.dataStatus.roads = roads.length ? 'measured' : 'no_data';
    report.dataStatus.sidewalks = sidewalks.length ? 'measured' : 'no_data';
    if (!roads.length) noData.push('roads');
    if (!sidewalks.length) noData.push('sidewalks');
    report.noData = noData;

    const note = (bucket, id, reason, severity, certain) => {
      bucket.push({ id, reason, severity, certainty: certain ? 'confirmed' : 'unconfirmed' });
    };

    // #3: an intersection against a box that spans more than the area of
    // interest is not evidence; it is recorded as unconfirmed.
    const certain = (other) => {
      const span = boxSpan(other.box);
      return span !== null && span <= this.maxSpanForCertainty;
    };
    const anyHit = (list, box) => {
      let hit = false, sure = false, unmeasurable = false;
      for (const other of list) {
        const r = intersects(box, other.box);
        if (r === null) { unmeasurable = true; continue; }
        if (r) { hit = true; if (certain(other)) sure = true; }
      }
      return { hit, sure, unmeasurable };
    };

    for (const g of sources.grass) {
      const sw = anyHit(sidewalks, g.box);
      const rd = anyHit(roads, g.box);
      if (sw.unmeasurable || rd.unmeasurable) note(report.findings.grass, g.name, 'grass_bounds_unknown', 'unconfirmed', false);
      if (sw.hit) note(report.findings.grass, g.name, 'grass_overlaps_sidewalk', 'high', sw.sure);
      if (rd.hit) note(report.findings.grass, g.name, 'grass_overlaps_road', 'high', rd.sure);
    }

    for (const b of sources.buildings) {
      const groundY = this.providers.sampleGroundY(b.position[0], b.position[2]);
      if (groundY === null || groundY === undefined) {
        note(report.findings.buildings, b.name, 'ground_unknown', 'unconfirmed', false);
      } else {
        const B = toBox(b.box);
        if (!B) note(report.findings.buildings, b.name, 'building_bounds_unknown', 'unconfirmed', false);
        else if (Math.abs(B.min[1] - groundY) > p.maxBuildingGroundDelta) {
          note(report.findings.buildings, b.name, 'building_floating_or_sunk', 'high', true);
        }
      }
      const offGridX = Math.abs(b.position[0] - Math.round(b.position[0] / p.gridMeters) * p.gridMeters);
      const offGridZ = Math.abs(b.position[2] - Math.round(b.position[2] / p.gridMeters) * p.gridMeters);
      if (offGridX > 0.05 || offGridZ > 0.05) note(report.findings.buildings, b.name, 'off_grid_1m', 'medium', true);
      const sw = anyHit(sidewalks, b.box);
      const rd = anyHit(roads, b.box);
      if (sw.hit) note(report.findings.buildings, b.name, 'building_intersects_sidewalk', 'high', sw.sure);
      if (rd.hit) note(report.findings.buildings, b.name, 'building_intersects_road', 'high', rd.sure);
      // #13: the profile's asset rules are read here, not merely declared.
      const B = toBox(b.box);
      if (B) {
        if (p.assetRules.originMinX && Math.abs(b.position[0] - B.min[0]) > 0.01) {
          note(report.findings.buildings, b.name, 'asset_origin_x_not_at_min', 'low', true);
        }
        if (p.assetRules.originYZero && groundY !== null && groundY !== undefined &&
            Math.abs(b.position[1] - groundY) > 0.01) {
          note(report.findings.buildings, b.name, 'asset_origin_y_not_at_ground', 'low', true);
        }
      }
    }

    for (const v of sources.vehicles) {
      const groundY = this.providers.sampleGroundY(v.position[0], v.position[2]);
      const V = toBox(v.box);
      if (groundY === null || groundY === undefined) {
        note(report.findings.vehicles, v.name, 'ground_unknown', 'unconfirmed', false);
      } else if (!V) {
        note(report.findings.vehicles, v.name, 'vehicle_bounds_unknown', 'unconfirmed', false);
      } else if (Math.abs(V.min[1] - groundY) > p.maxVehicleGroundDelta) {
        note(report.findings.vehicles, v.name, 'vehicle_not_on_ground', 'medium', true);
      }
      const sw = anyHit(sidewalks, v.box);
      if (sw.hit) note(report.findings.vehicles, v.name, 'vehicle_on_sidewalk', 'medium', sw.sure);
      // #5: a vehicle over no road at all is a finding in its own right.
      if (roads.length && V) {
        const overRoad = roads.some((r) => overlapsXZ(V, r.box) === true);
        if (!overRoad) note(report.findings.vehicles, v.name, 'vehicle_over_no_road', 'high', true);
      }
    }

    if (p.requireSidewalkForPedestrians) {
      for (const ped of sources.pedestrians) {
        const sw = anyHit(sidewalks, ped.box);
        if (sw.unmeasurable) note(report.findings.pedestrians, ped.name, 'pedestrian_bounds_unknown', 'unconfirmed', false);
        else if (!sw.hit) note(report.findings.pedestrians, ped.name, 'pedestrian_outside_sidewalk', 'medium', sw.sure);
      }
    }

    for (const bucket of Object.values(report.findings)) {
      for (const f of bucket) {
        if (f.certainty === 'confirmed') report.confirmed += 1;
        else report.unconfirmed += 1;
      }
    }
    for (const key of ['grass', 'buildings', 'vehicles', 'pedestrians']) {
      report.summary[key] = report.findings[key].length;
      report.summary.total += report.summary[key];
    }
    // #1 and #12: clean needs both no findings and no unmeasured category.
    report.clean = report.summary.total === 0 && noData.length === 0;
    report.measurable = noData.length === 0;

    this.auditLogs.push(report);
    if (this.auditLogs.length > 50) this.auditLogs.shift();
    return report;
  }

  // ------------------------------------------------------------- snapshot

  // #7: a snapshot records the transform and whether a destructive fix ran, so
  // a rollback that cannot restore the geometry refuses instead of claiming it.
  takeSnapshot(label = 'snap') {
    const nodes = this.providers.getGrassMeshes()
      .concat(this.providers.getBuildings(), this.providers.getVehicles(), this.providers.getPedestrians())
      .map((n) => ({ name: n.name, position: [...n.position], scale: n.scale ?? 1, box: n.box }));
    const snap = { id: `${label}_${this.auditLogs.length}`, nodes, destructive: [], restored: 0 };
    this.snapshots.push(snap);
    if (this.snapshots.length > 20) this.snapshots.shift();
    return snap.id;
  }

  markDestructive(what) {
    const snap = this.snapshots[this.snapshots.length - 1];
    if (snap) snap.destructive.push(what);
  }

  // #8: reports how many nodes actually came back, and refuses when a
  // destructive fix means the snapshot cannot describe the scene any more.
  undoLastSnapshot() {
    const snap = this.snapshots.pop();
    if (!snap) return { restored: 0, refused: false, reason: 'no snapshot' };
    if (snap.destructive.length && !this.providers.applySnapshot) {
      return { restored: 0, refused: true, reason: `cannot undo: ${snap.destructive.join(', ')} changed geometry` };
    }
    let restored = 0;
    if (this.providers.applySnapshot) {
      restored = this.providers.applySnapshot(snap) ?? 0;
    } else {
      for (const saved of snap.nodes) {
        const live = this.providers.getBuildings().concat(this.providers.getVehicles())
          .find((n) => n.name === saved.name);
        if (!live) continue;
        live.position = [...saved.position];
        live.scale = saved.scale;
        live.box = saved.box;
        restored += 1;
      }
    }
    return { restored, refused: false, reason: restored ? 'restored' : 'nothing matched' };
  }

  // --------------------------------------------------------------- pipeline

  // #9: the rollback is weighted by severity, so swapping a high finding for a
  // low one is not a tie, and the gate still overrides when it fails.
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

    const weight = (r) => r.findings
      ? Object.values(r.findings).flat().reduce((s, f) => s + (SEVERITY_WEIGHT[f.severity] ?? 1), 0)
      : (r.total ?? 0);
    const auditWorse = weight(after) > weight(before);
    const gateFailed = gate !== null && gate.ok === false;
    let rolledBack = auditWorse || gateFailed;
    let undo = null;
    if (rolledBack) {
      undo = this.undoLastSnapshot();
      if (undo.refused) {
        // The rollback was not possible; say so rather than report a clean state.
        rolledBack = false;
      }
    }
    return {
      snapshotId: snapId,
      before: before.summary,
      after: rolledBack ? before.summary : after.summary,
      beforeWeight: weight(before),
      afterWeight: weight(after),
      gate,
      executed,
      rolledBack,
      rolledBackBecause: auditWorse ? 'audit_severity_worse' : (gateFailed ? 'gate_failed' : null),
      undo,
    };
  }

  // ------------------------------------------------------------------ fixes

  // #2 kept from the first pass: shrink, never sink, and never clip (clipping
  // changes the UVs and the grass reads cut).
  fixGrass() {
    const grass = this.providers.getGrassMeshes();
    const obstacles = this.providers.getRoads().concat(this.providers.getSidewalks());
    let count = 0;
    for (const g of grass) {
      const hits = obstacles.some((o) => intersects(g.box, o.box) === true);
      if (!hits) continue;
      let lo = 0.0, hi = 1.0, best = null;
      for (let i = 0; i < 24; i++) {
        const mid = (lo + hi) / 2;
        const shrunk = this._scaledBox(g.box, mid);
        if (!shrunk) break;
        if (obstacles.some((o) => intersects(shrunk, o.box) === true)) lo = mid;
        else { best = mid; hi = mid; }
      }
      if (best === null) continue;
      if (this.providers.scaleObject) this.providers.scaleObject(g, best);
      g.scale = (g.scale ?? 1) * best;
      g.box = this._scaledBox(g.box, best);
      g.fix = 'scaled_to_fit';
      g.fixScale = best;
      this.markDestructive(`scaled ${g.name}`);
      count++;
    }
    return count;
  }

  _scaledBox(b, s) {
    const B = toBox(b);
    if (!B) return null;
    const c = boxCenter(B);
    const h = [(B.max[0] - B.min[0]) / 2 * s, (B.max[1] - B.min[1]) / 2 * s, (B.max[2] - B.min[2]) / 2 * s];
    return { min: [c[0] - h[0], c[1] - h[1], c[2] - h[2]], max: [c[0] + h[0], c[1] + h[1], c[2] + h[2]] };
  }

  // #6: search the nearest free cell in both axes, bounded, and reject any move
  // that would create a new intersection.
  fixBuildings() {
    const grid = this.profile.gridMeters;
    const buildings = this.providers.getBuildings();
    const obstacles = this.providers.getSidewalks().concat(this.providers.getRoads());
    let count = 0;
    for (const b of buildings) {
      const start = [...b.position];
      const startBox = toBox(b.box);
      if (!startBox) continue;
      const groundY = this.providers.sampleGroundY(start[0], start[2]);
      const yFix = (groundY === null || groundY === undefined) ? 0 : groundY - startBox.min[1];
      let placed = null;
      for (let r = 0; r <= 8 && placed === null; r++) {
        for (const [dx, dz] of EngineArchitectPro._ring(r)) {
          const x = Math.round((start[0] + dx * grid) / grid) * grid;
          const z = Math.round((start[2] + dz * grid) / grid) * grid;
          const candidate = shifted(startBox, x - start[0], yFix, z - start[2]);
          if (obstacles.some((o) => intersects(candidate, o.box) === true)) continue;
          if (buildings.some((o) => o !== b && intersects(candidate, o.box) === true)) continue;
          placed = { x, y: start[1] + yFix, z, box: candidate };
          break;
        }
      }
      if (!placed) continue; // no free cell: leave it alone rather than push it into something
      const moved = Math.abs(placed.x - start[0]) > 1e-6 || Math.abs(placed.z - start[2]) > 1e-6 || Math.abs(yFix) > 1e-6;
      if (!moved) continue;
      b.position = [placed.x, placed.y, placed.z];
      b.box = placed.box;
      this.markDestructive(`moved ${b.name}`);
      count++;
    }
    return count;
  }

  static _ring(r) {
    if (r === 0) return [[0, 0]];
    const out = [];
    for (let i = -r; i <= r; i++) {
      out.push([i, -r], [i, r], [-r, i], [r, i]);
    }
    return out;
  }

  // #5: project onto the nearest lane, do not drop the car onto whatever is
  // underneath it.
  fixVehicles() {
    const vehicles = this.providers.getVehicles();
    const roads = this.providers.getRoads();
    let count = 0;
    for (const v of vehicles) {
      const V = toBox(v.box);
      if (!V) continue;
      const overRoad = roads.some((r) => overlapsXZ(V, r.box) === true);
      if (!overRoad) {
        if (!this.providers.projectVehicleToLane) continue; // cannot fix honestly
        this.providers.projectVehicleToLane(v, roads);
        this.markDestructive(`projected ${v.name}`);
        count++;
        continue;
      }
      const groundY = this.providers.sampleGroundY(v.position[0], v.position[2]);
      if (groundY === null || groundY === undefined) continue;
      const dy = groundY - V.min[1];
      if (Math.abs(dy) < 1e-6) continue;
      v.position[1] += dy;
      v.box = shifted(V, 0, dy, 0);
      this.markDestructive(`lifted ${v.name}`);
      count++;
    }
    return count;
  }

  fixPedestrians() {
    const sidewalks = this.providers.getSidewalks();
    let count = 0;
    for (const ped of this.providers.getPedestrians()) {
      if (!sidewalks.length) continue;
      const P = toBox(ped.box);
      if (!P) continue;
      const onSidewalk = sidewalks.some((sw) => intersects(P, sw.box) === true);
      if (onSidewalk) continue;
      let best = null, bestDist = Infinity;
      for (const sw of sidewalks) {
        const c = boxCenter(sw.box);
        if (!c) continue;
        const d = (ped.position[0] - c[0]) ** 2 + (ped.position[2] - c[2]) ** 2;
        if (d < bestDist) { bestDist = d; best = sw; }
      }
      if (!best) continue;
      const B = toBox(best.box);
      const clamp = (v, lo, hi) => Math.min(Math.max(v, lo + 0.5), hi - 0.5);
      const x = clamp(ped.position[0], B.min[0], B.max[0]);
      const z = clamp(ped.position[2], B.min[2], B.max[2]);
      const groundY = this.providers.sampleGroundY(x, z);
      if (groundY === null || groundY === undefined) continue; // never teleport to an unknown height
      ped.position = [x, groundY, z];
      ped.box = shifted(P, x - ped.position[0], groundY - P.min[1], z - ped.position[2]);
      this.markDestructive(`moved ${ped.name}`);
      count++;
    }
    return count;
  }

  // ------------------------------------------------------------------ model

  // #10: no parseable answer means no action, and #11: the key travels in a
  // header, never in the URL.
  async sendPrompt(userText, options = {}) {
    const { apiKey = '', model = 'gemini-2.5-flash', endpoint = 'https://generativelanguage.googleapis.com/v1beta' } = options;
    const audit = this.auditScene('pre_prompt');
    if (!apiKey) {
      return { skipped: true, reason: 'no api key: nothing was changed', audit: audit.summary };
    }
    const prompt = [
      'You are a scene engineer. Reply with JSON only.',
      `Profile: ${this.profile.name}`,
      `Request: ${userText}`,
      `Findings: ${JSON.stringify({ confirmed: audit.confirmed, unconfirmed: audit.unconfirmed, summary: audit.summary })}`,
      'Choose from ["fix_grass","fix_buildings","fix_vehicles","fix_pedestrians"].',
      'Answer {"actions":[...],"diagnosis":"..."}',
    ].join('\n');

    let response;
    try {
      response = await fetch(`${endpoint}/models/${encodeURIComponent(model)}:generateContent`, {
        method: 'POST',
        headers: { 'Content-Type': 'application/json', 'x-goog-api-key': apiKey },
        body: JSON.stringify({ contents: [{ role: 'user', parts: [{ text: prompt }] }] }),
      });
    } catch (error) {
      return { skipped: true, reason: `request failed: ${error.message}`, audit: audit.summary };
    }
    if (!response.ok) {
      return { skipped: true, reason: `api returned ${response.status}: nothing was changed`, audit: audit.summary };
    }
    let raw = '';
    try {
      const data = await response.json();
      raw = data?.candidates?.[0]?.content?.parts?.[0]?.text || '';
    } catch (error) {
      return { skipped: true, reason: 'reply was not json: nothing was changed', audit: audit.summary };
    }
    const parsed = this._parseJson(raw);
    if (!parsed || !Array.isArray(parsed.actions) || !parsed.actions.length) {
      return { skipped: true, reason: 'no actions in the reply: nothing was changed', audit: audit.summary };
    }
    const allowed = ['fix_grass', 'fix_buildings', 'fix_vehicles', 'fix_pedestrians'];
    const actions = parsed.actions.filter((a) => allowed.includes(a));
    if (!actions.length) return { skipped: true, reason: 'reply named no known action', audit: audit.summary };
    return this.runPipelineWithGate(actions, options.gateRun ?? null);
  }

  // #15: the first balanced object, not the first brace to the last.
  _parseJson(raw) {
    if (typeof raw !== 'string') return null;
    const start = raw.indexOf('{');
    if (start < 0) return null;
    let depth = 0, inString = false, escape = false;
    for (let i = start; i < raw.length; i++) {
      const ch = raw[i];
      if (inString) {
        if (escape) escape = false;
        else if (ch === '\\') escape = true;
        else if (ch === '"') inString = false;
        continue;
      }
      if (ch === '"') inString = true;
      else if (ch === '{') depth += 1;
      else if (ch === '}') {
        depth -= 1;
        if (depth === 0) {
          try {
            return JSON.parse(raw.slice(start, i + 1));
          } catch {
            return null;
          }
        }
      }
    }
    return null;
  }

  // ---------------------------------------------------------------- capture

  // #16: the camera's whole state is saved and put back, and the render goes to
  // a target when one is offered instead of forcing a synchronous frame.
  captureMultiAngle(offsets = [[0, 0, 0], [18, 12, 18], [-18, 12, 18]]) {
    if (!this.renderer || typeof this.renderer.getCameraState !== 'function') {
      return { frames: [], error: 'no renderer adapter: capture is not available here' };
    }
    const saved = this.renderer.getCameraState();
    const frames = [];
    try {
      for (const [dx, dy, dz] of offsets) {
        this.renderer.setCameraState({
          position: [saved.position[0] + dx, saved.position[1] + dy, saved.position[2] + dz],
          target: saved.target,
          up: saved.up,
          fov: saved.fov,
          aspect: saved.aspect,
        });
        frames.push(this.renderer.renderToTarget
          ? this.renderer.renderToTarget()
          : this.renderer.capture());
      }
    } finally {
      this.renderer.setCameraState(saved);
    }
    return { frames, error: null };
  }

  // -------------------------------------------------------------------- ui

  mount(container) {
    if (typeof document === 'undefined' || !container) return null;
    const el = document.createElement('div');
    el.style.cssText = 'position:fixed;top:12px;right:12px;width:320px;padding:10px;z-index:9999;'
      + 'background:rgba(15,23,42,.94);color:#f8fafc;border:1px solid #334155;border-radius:10px;'
      + 'font-family:system-ui,sans-serif;font-size:12px;direction:rtl;';
    el.innerHTML = '<div style="font-weight:700">Engine Architect Pro</div>'
      + '<div data-role="log" style="margin-top:6px;max-height:220px;overflow:auto"></div>';
    const log = el.querySelector('[data-role="log"]');
    const auditBtn = document.createElement('button');
    auditBtn.textContent = 'فحص';
    auditBtn.onclick = () => {
      const r = this.auditScene('manual');
      log.textContent = `مؤكد ${r.confirmed} · غير مؤكد ${r.unconfirmed} · `
        + (r.measurable ? 'كل الفئات مقاسة' : `مفيش بيانات: ${r.noData.join(', ')}`);
    };
    el.appendChild(auditBtn);
    container.appendChild(el);
    this.ui = { el, log };
    return el;
  }

  // #14: the panel and its handler go away with the object.
  dispose() {
    if (this.ui && this.ui.el && this.ui.el.parentNode) {
      this.ui.el.parentNode.removeChild(this.ui.el);
    }
    this.ui = null;
    this.snapshots.length = 0;
    this.auditLogs.length = 0;
  }

  exportAuditJSON() {
    return JSON.stringify({ profile: this.profile, logs: this.auditLogs }, null, 2);
  }
}
